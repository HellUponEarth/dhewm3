#!/bin/bash
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# views.sh TAG [cvar value ...]: five views of the room
t=$1; shift
(./run.sh a_$t "$@" & CX=600 CY=200 CZ=150 YAW=200 PITCH=25 ./run.sh b_$t "$@" & CX=330 CY=-200 CZ=60 YAW=90 PITCH=-10 ./run.sh c_$t "$@" & CX=620 CY=-220 CZ=180 YAW=160 PITCH=30 ./run.sh d_$t "$@" & wait
CX=320 CY=0 CZ=20 YAW=0 PITCH=-60 ./run.sh e_$t "$@" & CX=40 CY=-200 CZ=70 YAW=30 PITCH=0 ./run.sh f_$t "$@" & CX=600 CY=0 CZ=70 YAW=180 PITCH=0 ./run.sh g_$t "$@" & wait) > /dev/null
