# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# Code Modification - Remaster AI Upscaler
"""
esrgan.py - Real-ESRGAN 4x upscaling for d3remaster.py, run by the tool itself.

Why it exists: Upscayl and similar front ends only read common picture formats and run as a
separate program per image. The texture tool already has every texture in memory, so it runs the
network directly: the official Real-ESRGAN weights (BSD-3-Clause, xinntao/Real-ESRGAN releases)
are downloaded once, their PyTorch checkpoint is read without PyTorch, the network is written as an
ONNX graph and onnxruntime runs it on the GPU (DirectML on Windows, so any DX12 GPU works) or, when
no GPU provider is installed, on the CPU.

Needs numpy, onnx and onnxruntime-directml (or onnxruntime). No PyTorch.

Models:
  x4plus   RealESRGAN_x4plus (RRDBNet, 64 MB): the best quality for photographic / painted textures
  general  realesr-general-x4v3 (SRVGGNetCompact, 5 MB): about 10x faster, a little softer
"""

import hashlib
import io
import os
import pickle
import sys
import time
import urllib.request
import zipfile

import numpy as np

MODELS = {
    "x4plus": {
        "url": "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.1.0/RealESRGAN_x4plus.pth",
        "sha256": "4fa0d38905f75ac06eb49a7951b426670021be3018265fd191d2125df9d682f1",
        "arch": "rrdb",
    },
    "general": {
        "url": "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesr-general-x4v3.pth",
        "sha256": "8dc7edb9ac80ccdc30c3a5dca6616509367f05fbc184ad95b731f05bece96292",
        "arch": "compact",
    },
}

# Bumped when the generated graph changes, so a cached .onnx from an older tool is rebuilt.
GRAPH_VERSION = 1


# ---------------------------------------------------------------------------------------------
# PyTorch checkpoint reader (zip format) without PyTorch
# ---------------------------------------------------------------------------------------------

_STORAGE_DTYPES = {
    "FloatStorage": np.float32,
    "HalfStorage": np.float16,
    "DoubleStorage": np.float64,
    "LongStorage": np.int64,
    "IntStorage": np.int32,
    "ByteStorage": np.uint8,
}


class _StorageType:
    def __init__(self, name):
        self.dtype = _STORAGE_DTYPES[name]


def _rebuild_tensor(storage, offset, size, stride, *unused):
    itemsize = storage.dtype.itemsize
    return np.lib.stride_tricks.as_strided(
        storage[offset:], shape=tuple(size), strides=tuple(s * itemsize for s in stride)).copy()


def _rebuild_parameter(data, *unused):
    return data


def load_checkpoint(path):
    """state dict of a .pth file as {name: numpy array}"""
    zf = zipfile.ZipFile(path)
    pkl = next(n for n in zf.namelist() if n.endswith("/data.pkl") or n == "data.pkl")
    root = pkl[:-len("data.pkl")]

    class Unpickler(pickle.Unpickler):
        def find_class(self, module, name):
            if module == "torch._utils" and name == "_rebuild_tensor_v2":
                return _rebuild_tensor
            if module == "torch._utils" and name == "_rebuild_parameter":
                return _rebuild_parameter
            if module == "torch" and name in _STORAGE_DTYPES:
                return _StorageType(name)
            if module == "collections" and name == "OrderedDict":
                import collections
                return collections.OrderedDict
            # a checkpoint is data: refuse anything else instead of importing code
            raise pickle.UnpicklingError("unexpected object %s.%s in %s" % (module, name, path))

        def persistent_load(self, pid):
            # ('storage', storage type, key, location, numel)
            kind, stype, key = pid[0], pid[1], pid[2]
            if kind != "storage":
                raise pickle.UnpicklingError("unexpected persistent id %r" % (pid,))
            return np.frombuffer(zf.read(root + "data/" + str(key)), dtype=stype.dtype)

    state = Unpickler(io.BytesIO(zf.read(pkl))).load()
    for key in ("params_ema", "params"):
        if isinstance(state, dict) and key in state:
            state = state[key]
            break
    return {k: np.ascontiguousarray(v, dtype=np.float32) for k, v in state.items()}


# ---------------------------------------------------------------------------------------------
# ONNX graph of the two Real-ESRGAN architectures
# ---------------------------------------------------------------------------------------------

class _Graph:
    def __init__(self, weights):
        from onnx import helper
        self.helper = helper
        self.w = weights
        self.nodes = []
        self.inits = []
        self.n = 0

    def name(self, base):
        self.n += 1
        return "%s_%d" % (base, self.n)

    def const(self, array, base="c"):
        from onnx import numpy_helper
        name = self.name(base)
        self.inits.append(numpy_helper.from_array(np.asarray(array, dtype=np.float32), name))
        return name

    def op(self, op_type, inputs, **attrs):
        out = self.name(op_type.lower())
        self.nodes.append(self.helper.make_node(op_type, inputs, [out], **attrs))
        return out

    def conv(self, x, prefix):
        w = self.const(self.w[prefix + ".weight"], prefix + ".w")
        b = self.const(self.w[prefix + ".bias"], prefix + ".b")
        k = self.w[prefix + ".weight"].shape[2]
        return self.op("Conv", [x, w, b], kernel_shape=[k, k], pads=[k // 2] * 4)

    def lrelu(self, x):
        return self.op("LeakyRelu", [x], alpha=0.2)

    def prelu(self, x, prefix):
        slope = self.w[prefix + ".weight"].reshape(-1, 1, 1)
        return self.op("PRelu", [x, self.const(slope, prefix + ".slope")])

    def scaled_add(self, x, residual, scale):
        return self.op("Add", [self.op("Mul", [x, self.const(np.float32(scale))]), residual])

    def nearest(self, x, factor):
        # torch's F.interpolate(mode="nearest") samples floor(dst / factor)
        scales = self.const(np.array([1, 1, factor, factor], np.float32), "scales")
        return self.op("Resize", [x, "", scales], mode="nearest",
                       coordinate_transformation_mode="asymmetric", nearest_mode="floor")


def _rrdb_graph(g, x):
    def rdb(x, p):
        feats = [x]
        for i in range(1, 5):
            inp = feats[0] if len(feats) == 1 else g.op("Concat", feats, axis=1)
            feats.append(g.lrelu(g.conv(inp, "%s.conv%d" % (p, i))))
        x5 = g.conv(g.op("Concat", feats, axis=1), p + ".conv5")
        return g.scaled_add(x5, x, 0.2)

    feat = g.conv(x, "conv_first")
    body = feat
    blocks = sorted({int(k.split(".")[1]) for k in g.w if k.startswith("body.")})
    for b in blocks:
        out = body
        for r in (1, 2, 3):
            out = rdb(out, "body.%d.rdb%d" % (b, r))
        body = g.scaled_add(out, body, 0.2)
    feat = g.op("Add", [feat, g.conv(body, "conv_body")])
    feat = g.lrelu(g.conv(g.nearest(feat, 2), "conv_up1"))
    feat = g.lrelu(g.conv(g.nearest(feat, 2), "conv_up2"))
    return g.conv(g.lrelu(g.conv(feat, "conv_hr")), "conv_last")


def _compact_graph(g, x):
    # body.0 conv, body.1 PReLU, then (conv, PReLU) pairs, and a last conv to 3 * 4 * 4 channels
    layers = sorted({int(k.split(".")[1]) for k in g.w if k.startswith("body.")})
    h = x
    for i in layers:
        if g.w["body.%d.weight" % i].ndim == 4:
            h = g.conv(h, "body.%d" % i)
        else:
            h = g.prelu(h, "body.%d" % i)
    out = g.op("DepthToSpace", [h], blocksize=4, mode="CRD")
    return g.op("Add", [out, g.nearest(x, 4)])


def build_onnx(weights, arch, path):
    import onnx
    from onnx import TensorProto, helper
    g = _Graph(weights)
    x = "input"
    y = (_rrdb_graph if arch == "rrdb" else _compact_graph)(g, x)
    g.nodes.append(helper.make_node("Identity", [y], ["output"]))
    graph = helper.make_graph(
        g.nodes, "realesrgan_" + arch,
        [helper.make_tensor_value_info("input", TensorProto.FLOAT, [1, 3, "h", "w"])],
        [helper.make_tensor_value_info("output", TensorProto.FLOAT, [1, 3, "h4", "w4"])],
        g.inits)
    model = helper.make_model(graph, opset_imports=[helper.make_opsetid("", 13)],
                              producer_name="d3remaster")
    model.ir_version = 7
    onnx.checker.check_model(model)
    tmp = path + ".part"
    onnx.save(model, tmp)
    os.replace(tmp, path)


# ---------------------------------------------------------------------------------------------
# Download, session and tiled inference
# ---------------------------------------------------------------------------------------------

def _sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def prepare(model, cache_dir):
    """path of the ONNX model, downloading the weights and building the graph when needed"""
    info = MODELS[model]
    os.makedirs(cache_dir, exist_ok=True)
    onnx_path = os.path.join(cache_dir, "realesrgan_%s_v%d.onnx" % (model, GRAPH_VERSION))
    if os.path.isfile(onnx_path):
        return onnx_path
    pth = os.path.join(cache_dir, os.path.basename(info["url"]))
    if not os.path.isfile(pth) or _sha256(pth) != info["sha256"]:
        print("downloading %s ..." % info["url"])
        tmp = pth + ".part"
        urllib.request.urlretrieve(info["url"], tmp)
        if _sha256(tmp) != info["sha256"]:
            os.remove(tmp)
            raise RuntimeError("download of %s is damaged (checksum mismatch)" % info["url"])
        os.replace(tmp, pth)
    print("building the %s network ..." % model)
    build_onnx(load_checkpoint(pth), info["arch"], onnx_path)
    return onnx_path


class Upscaler4x:
    """one onnxruntime session; upscale() takes and returns float32 RGB in 0..1"""

    def __init__(self, onnx_path, tile=256, device="auto"):
        import onnxruntime as ort
        available = ort.get_available_providers()
        wanted = {"auto": ["DmlExecutionProvider", "CUDAExecutionProvider", "CPUExecutionProvider"],
                  "gpu": ["DmlExecutionProvider", "CUDAExecutionProvider"],
                  "cpu": ["CPUExecutionProvider"]}[device]
        providers = [p for p in wanted if p in available]
        if not providers:
            raise RuntimeError("no onnxruntime GPU provider; install onnxruntime-directml (have: %s)"
                               % ", ".join(available))
        so = ort.SessionOptions()
        if providers[0] == "DmlExecutionProvider":
            # DirectML requires these two settings
            so.enable_mem_pattern = False
            so.execution_mode = ort.ExecutionMode.ORT_SEQUENTIAL
        so.log_severity_level = 3
        self.session = ort.InferenceSession(onnx_path, so, providers=providers)
        self.provider = self.session.get_providers()[0]
        self.tile = tile
        self.rest = 0.0     # pause after each tile, in tile times: leaves the GPU to a game that is running

    def run(self, x):
        start = time.perf_counter()
        out = self.session.run(["output"], {"input": x[None].transpose(0, 3, 1, 2).copy()})[0]
        if self.rest > 0.0:
            time.sleep(self.rest * (time.perf_counter() - start))
        return out[0].transpose(1, 2, 0)

    def upscale(self, rgb, wrap=True, overlap=16):
        """4x upscale of an HxWx3 image. wrap: the image tiles, so the network sees the opposite
        edge beyond each border and the result tiles without a seam"""
        h, w = rgb.shape[:2]
        p = overlap
        src = np.pad(rgb.astype(np.float32), ((p, p), (p, p), (0, 0)), mode="wrap" if wrap else "reflect")
        t = self.tile
        if h <= t and w <= t:
            return self.run(src)[4 * p:4 * (p + h), 4 * p:4 * (p + w)]
        # every tile gets the same input size (GPU providers compile per shape): pad the far edges
        th, tw = min(t, h), min(t, w)
        ny, nx = -(-h // th), -(-w // tw)
        src = np.pad(src, ((0, ny * th - h), (0, nx * tw - w), (0, 0)), mode="edge")
        out = np.empty((4 * h, 4 * w, 3), np.float32)
        for ty in range(ny):
            for tx in range(nx):
                y0, x0 = ty * th, tx * tw
                res = self.run(src[y0:y0 + th + 2 * p, x0:x0 + tw + 2 * p])
                hh, ww = min(th, h - y0), min(tw, w - x0)
                out[4 * y0:4 * (y0 + hh), 4 * x0:4 * (x0 + ww)] = \
                    res[4 * p:4 * (p + hh), 4 * p:4 * (p + ww)]
        return out


if __name__ == "__main__":
    # esrgan.py <model> <cache dir> <in.png> <out.png> [cpu]: a quick standalone test
    from PIL import Image
    path = prepare(sys.argv[1], sys.argv[2])
    up = Upscaler4x(path, device=sys.argv[5] if len(sys.argv) > 5 else "auto")
    print("provider:", up.provider)
    img = np.asarray(Image.open(sys.argv[3]).convert("RGB")).astype(np.float32) / 255.0
    res = up.upscale(img)
    Image.fromarray(np.clip(res * 255 + 0.5, 0, 255).astype(np.uint8)).save(sys.argv[4])
# End of Code Modification - Remaster AI Upscaler
