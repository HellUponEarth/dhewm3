#!/bin/bash
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Brings a branch that still has neo/game and neo/d3xp onto a branch that has the one copy: makes one copy of the branch
# and of the commit it started from, and applies the difference. Works in a scratch folder; the result is a new branch.
#
#	late_branch.sh BRANCH ONTO NEWBRANCH
set -e
branch=$1 onto=$2 new=$3
tool=$(cd "$(dirname "$0")" && pwd)/onecopy.py
top=$(git rev-parse --show-toplevel)
# the newest commit both have that still has two copies: ONTO's history before its merge
merged=$(git -C "$top" log --format=%H --diff-filter=D -1 "$onto" -- neo/d3xp/Entity.cpp)
start=$(git -C "$top" merge-base "$branch" "$merged^")
work=$(mktemp -d)
trap 'git -C "$top" worktree remove --force "$work/t"' EXIT
git -C "$top" worktree add -q --detach "$work/t" "$start"
cd "$work/t"
python3 "$tool" merge --root neo
git add -A
git commit -qm "One game copy of $start"
was=$(git rev-parse HEAD)
git checkout -q --detach "$branch"
python3 "$tool" merge --root neo
git add -A
now=$(git commit-tree "$(git write-tree)" -p "$was" -m "$(git log -1 --format=%s "$branch")

The changes of $branch, on the one copy of the game code.")
git reset -q --hard
git checkout -q -b "$new" "$onto"
if ! git cherry-pick "$now"; then
	git cherry-pick --abort
	echo "conflicts: git checkout $new && git cherry-pick $now" >&2
	exit 1
fi
