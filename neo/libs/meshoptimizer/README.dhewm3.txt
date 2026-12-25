meshoptimizer 1.3 (https://github.com/zeux/meshoptimizer, commit 67a14bf4845963b35b67f857234ab3baf62260d9), MIT.
src/ and clusterlod.h (from demo/, MIT: levels of detail in small pieces) are vendored, unchanged. Used by the Vulkan renderer: meshlet building (clusterizer), LOD
simplification (simplifier) and, later, opacity micromaps (opacitymap).
