// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __UNIONFIND_H__
#define __UNIONFIND_H__

/*
===============================================================================

	Which items belong together, for pieces of meshes that share corners or edges

	Each item starts as its own parent. To join two groups, make the root of one the parent of the other's:
	parent[UnionFind_Root( parent, a )] = UnionFind_Root( parent, b ). Works on idList and std::vector, and needs
	nothing of idlib, because the relief mesher doesn't either.

===============================================================================
*/

/*
====================
UnionFind_Root

	The item that stands for the whole group. Shortens the way there for the next time.
====================
*/
template< class list_t >
inline int UnionFind_Root( list_t &parent, int i ) {
	while ( parent[i] != i ) {
		parent[i] = parent[parent[i]];
		i = parent[i];
	}
	return i;
}

#endif /* !__UNIONFIND_H__ */
