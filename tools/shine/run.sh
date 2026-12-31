#!/bin/bash
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# run.sh NAME [cvar value ...]; env LIGHTS LIGHT CX CY CZ PITCH YAW FRAMES W H T MAP EXE SHINELIST
S=${SHINE_WORK:-/tmp/shine}; n=$1; shift; cd $S; rm -rf out/$n; mkdir -p out/$n; chmod 777 out out/$n; export HOME=$S/out/$n XDG_DATA_HOME=$S/out/$n XDG_CONFIG_HOME=$S/out/$n SDL_AUDIODRIVER=dummy
export VK_DRIVER_FILES=$(ls /usr/share/vulkan/icd.d/lvp_icd*.json)
A=(); while [ $# -gt 0 ]; do A+=(+set $1 $2); shift 2; done
timeout -k 5 ${T:-300} setpriv --reuid=nobody --regid=nogroup --clear-groups xvfb-run -n $(( 100 + $(echo $n | cksum | cut -d" " -f1) % 800 )) -s "-screen 0 1280x720x24" setarch -R ${EXE:-./dhewm3} +set fs_basepath $S/${MAP:-t} +set fs_savepath $HOME +set com_launcher 0 +set com_skipIntro 1 +set r_fullscreen 0 +set r_mode -1 +set r_customWidth ${W:-640} +set r_customHeight ${H:-360} +set s_noSound 1 +set r_vkDynamicResolution 0 +set r_swapInterval 0 +set com_coresVersion 1 +set r_vkGI 0 +set r_vkVolumetricFog 0 +set r_pbr 1 +set r_vkAutoExposure 0 +set r_vkVignette 0 +set r_vkChromaticAberration 0 +set r_vkFilmGrain 0 +set r_vkBloom 0 +set r_vkMotionBlur 0 "${A[@]}" +map t > out/$n.log 2>&1; echo "$n exit $?"
