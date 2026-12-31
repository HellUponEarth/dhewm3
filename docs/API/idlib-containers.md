# idlib-containers

Made by tools/api/api.py, see [README](README.md).

## neo/idlib/containers/BTree.h

- class `class idBTree`
- method `idBTree::idBTree<objType, keyType, maxChildrenPerNode>( void )`
- method `idBTree::~idBTree<objType, keyType, maxChildrenPerNode>( void )`
- method `idBTreeNode<objType, keyType> *idBTree::Add( objType *object, keyType key )` add an object to the tree
- method `idBTreeNode<objType, keyType> *idBTree::AllocNode( void )`
- method `idBTreeNode<objType, keyType> *idBTree::GetNext( idBTreeNode<objType, keyType> *node ) const` goes through all nodes of the tree
- method `idBTreeNode<objType, keyType> *idBTree::GetNextLeaf( idBTreeNode<objType, keyType> *node ) const` goes through all leaf nodes of the tree
- method `idBTreeNode<objType, keyType> *idBTree::GetRoot( void ) const` returns the root node of the tree
- method `idBTreeNode<objType, keyType> *idBTree::MergeNodes( idBTreeNode<objType, keyType> *node1, idBTreeNode<objType, keyType> *node2 )`
- method `int idBTree::GetNodeCount( void ) const` returns the total number of nodes in the tree
- method `objType *idBTree::Find( keyType key ) const` find an object using the given key
- method `objType *idBTree::FindLargestSmallerEqual( keyType key ) const` find an object with the largest key smaller equal the given key
- method `objType *idBTree::FindSmallestLargerEqual( keyType key ) const` find an object with the smallest key larger equal the given key
- method `void idBTree::CheckTree( void ) const`
- method `void idBTree::CheckTree_r( idBTreeNode<objType, keyType> *node, int &numNodes ) const`
- method `void idBTree::FreeNode( idBTreeNode<objType, keyType> *node )`
- method `void idBTree::Init( void )`
- method `void idBTree::Remove( idBTreeNode<objType, keyType> *node )` remove an object node from the tree
- method `void idBTree::Shutdown( void )`
- method `void idBTree::SplitNode( idBTreeNode<objType, keyType> *node )`
- member `idBTreeNode<objType, keyType> *idBTree::root`
- member `idBlockAlloc<idBTreeNode<objType, keyType>, 128> idBTree::nodeAllocator`
- class `class idBTreeNode`
- member `idBTreeNode<objType, keyType> *idBTreeNode::firstChild` first child
- member `idBTreeNode<objType, keyType> *idBTreeNode::lastChild` last child
- member `idBTreeNode<objType, keyType> *idBTreeNode::next` next sibling
- member `idBTreeNode<objType, keyType> *idBTreeNode::parent` parent node
- member `idBTreeNode<objType, keyType> *idBTreeNode::prev` prev sibling
- member `int idBTreeNode::numChildren` number of children
- member `keyType idBTreeNode::key` key used for sorting
- member `objType *idBTreeNode::object` if != NULL pointer to object stored in leaf node

## neo/idlib/containers/BinSearch.h

- function `int idBinSearch_Greater( const type *array, const int arraySize, const type &value )` Finds the first array element which is greater than the given value.
- function `int idBinSearch_GreaterEqual( const type *array, const int arraySize, const type &value )` Finds the first array element which is greater than or equal to the given value.
- function `int idBinSearch_Less( const type *array, const int arraySize, const type &value )` idBinSearch_GreaterEqual Finds the last array element which is smaller than the given value.
- function `int idBinSearch_LessEqual( const type *array, const int arraySize, const type &value )` idBinSearch_GreaterEqual Finds the last array element which is smaller than or equal to the given value.

## neo/idlib/containers/HashIndex.cpp

- method `int idHashIndex::GetSpread( void ) const` returns number in the range [0-100] representing the spread over the hash table
- method `void idHashIndex::Allocate( const int newHashSize, const int newIndexSize )`
- method `void idHashIndex::Free( void )` free allocated memory
- method `void idHashIndex::Init( const int initialHashSize, const int initialIndexSize )`
- method `void idHashIndex::ResizeIndex( const int newIndexSize )` force resizing the index, current hash table stays intact

## neo/idlib/containers/HashIndex.h

- macro `#define DEFAULT_HASH_GRANULARITY` Fast hash table for indexes and arrays. Does not allocate memory until the first key/index pair is added.
- macro `#define DEFAULT_HASH_SIZE` Fast hash table for indexes and arrays. Does not allocate memory until the first key/index pair is added.
- class `class idHashIndex`
- method `idHashIndex &idHashIndex::operator=( const idHashIndex &other )`
- method `idHashIndex::idHashIndex( const int initialHashSize, const int initialIndexSize )`
- method `idHashIndex::idHashIndex( void )`
- method `idHashIndex::~idHashIndex( void )`
- method `int idHashIndex::First( const int key ) const` get the first index from the hash, returns -1 if empty hash entry
- method `int idHashIndex::GenerateKey( const char *string, bool caseSensitive ) const` returns a key for a string
- method `int idHashIndex::GenerateKey( const idVec3 &v ) const` returns a key for a vector
- method `int idHashIndex::GenerateKey( const int n1, const int n2 ) const` returns a key for two integers
- method `int idHashIndex::GetHashSize( void ) const` get size of hash table
- method `int idHashIndex::GetIndexSize( void ) const` get size of the index
- method `int idHashIndex::Next( const int index ) const` get the next index from the hash, returns -1 if at the end of the hash chain
- method `size_t idHashIndex::Allocated( void ) const` returns total size of allocated memory
- method `size_t idHashIndex::Size( void ) const` returns total size of allocated memory including size of hash index type
- method `void idHashIndex::Add( const int key, const int index )` add an index to the hash, assumes the index has not yet been added to the hash
- method `void idHashIndex::Clear( const int newHashSize, const int newIndexSize )` clear and resize
- method `void idHashIndex::Clear( void )` clear the hash
- method `void idHashIndex::InsertIndex( const int key, const int index )` insert an entry into the index and add it to the hash, increasing all indexes >= index
- method `void idHashIndex::Remove( const int key, const int index )` remove an index from the hash
- method `void idHashIndex::RemoveIndex( const int key, const int index )` remove an entry from the index and remove it from the hash, decreasing all indexes >= index
- method `void idHashIndex::SetGranularity( const int newGranularity )` set granularity
- variable `static int[1] idHashIndex::INVALID_INDEX`
- member `int *idHashIndex::hash`
- member `int *idHashIndex::indexChain`
- member `int idHashIndex::granularity`
- member `int idHashIndex::hashMask`
- member `int idHashIndex::hashSize`
- member `int idHashIndex::indexSize`
- member `int idHashIndex::lookupMask`

## neo/idlib/containers/HashTable.h

- macro `#define __GNUC__`
- class `class idHashTable` General hash table. Slower than idHashIndex but it can also be used for linked lists and other data structures than just indexes or arrays.
- method `Type *idHashTable::GetIndex( int index ) const` the entire contents can be itterated over, but note that the exact index for a given element may change when new elements are added
- method `bool idHashTable::Get( const char *key, Type **value ) const`
- method `bool idHashTable::Remove( const char *key )`
- method `idHashTable::idHashTable<Type>( const idHashTable<Type> &map )` idHashTable&lt;Type>::idHashTable
- method `idHashTable::idHashTable<Type>( int newtablesize )` idHashTable&lt;Type>::idHashTable
- method `idHashTable::~idHashTable<Type>( void )`
- method `int idHashTable::GetHash( const char *key ) const`
- method `int idHashTable::GetSpread( void ) const`
- method `int idHashTable::Num( void ) const` the entire contents can be itterated over, but note that the exact index for a given element may change when new elements are added
- method `size_t idHashTable::Allocated( void ) const` returns total size of allocated memory
- method `size_t idHashTable::Size( void ) const` returns total size of allocated memory including size of hash table type
- method `void idHashTable::Clear( void )`
- method `void idHashTable::DeleteContents( void )`
- method `void idHashTable::Set( const char *key, Type &value )`
- member `hashnode_s **idHashTable::heads`
- member `int idHashTable::numentries`
- member `int idHashTable::tablesize`
- member `int idHashTable::tablesizemask`
- struct `struct idHashTable::hashnode_s`
- method `idHashTable::hashnode_s::hashnode_s( const char *k, Type v, hashnode_s *n )`
- method `idHashTable::hashnode_s::hashnode_s( const idStr &k, Type v, hashnode_s *n )`
- member `Type idHashTable::hashnode_s::value`
- member `hashnode_s *idHashTable::hashnode_s::next`
- member `idStr idHashTable::hashnode_s::key`

## neo/idlib/containers/Hierarchy.h

- class `class idHierarchy`
- method `bool idHierarchy::ParentedBy( const idHierarchy<type> &node ) const`
- method `idHierarchy::idHierarchy<type>( void )` idHierarchy&lt;type>::idHierarchy
- method `idHierarchy::~idHierarchy<type>( void )` idHierarchy&lt;type>::~idHierarchy
- method `idHierarchy<type> *idHierarchy::GetPriorSiblingNode( void ) const` Returns NULL if no parent, or if it is the first child.
- method `type *idHierarchy::GetChild( void ) const` first child of this node
- method `type *idHierarchy::GetNext( void ) const` Goes through all nodes of the hierarchy.
- method `type *idHierarchy::GetNextLeaf( void ) const` Goes through all leaf nodes of the hierarchy.
- method `type *idHierarchy::GetParent( void ) const` parent of this node
- method `type *idHierarchy::GetPriorSibling( void ) const` Returns NULL if no parent, or if it is the first child.
- method `type *idHierarchy::GetSibling( void ) const` next node with the same parent
- method `type *idHierarchy::Owner( void ) const` Gets the object that is associated with this node.
- method `void idHierarchy::MakeSiblingAfter( idHierarchy<type> &node )` Makes the given node a sibling after the passed in node.
- method `void idHierarchy::ParentTo( idHierarchy<type> &node )` Makes the given node the parent.
- method `void idHierarchy::RemoveFromHierarchy( void )` Removes the node from the hierarchy and adds it's children to the parent.
- method `void idHierarchy::RemoveFromParent( void )`
- method `void idHierarchy::SetOwner( type *object )` Sets the object that this node is associated with.
- member `idHierarchy<type> *idHierarchy::child`
- member `idHierarchy<type> *idHierarchy::parent`
- member `idHierarchy<type> *idHierarchy::sibling`
- member `type *idHierarchy::owner`

## neo/idlib/containers/LinkList.h

- class `class idLinkList` Circular linked list template
- method `bool idLinkList::InList( void ) const` Returns true if the node is in a list. If called on the head of a list, will always return false.
- method `bool idLinkList::IsListEmpty( void ) const` Returns true if the list is empty.
- method `idLinkList::idLinkList<type>( void )` idLinkList&lt;type>::idLinkList Node is initialized to be the head of an empty list
- method `idLinkList::~idLinkList<type>( void )` idLinkList&lt;type>::~idLinkList Removes the node from the list, or if it's the head of a list, removes all the nodes from the list.
- method `idLinkList<type> *idLinkList::ListHead( void ) const` Returns the head of the list. If the node isn't in a list, it returns a pointer to itself.
- method `idLinkList<type> *idLinkList::NextNode( void ) const` Returns the next node in the list, or NULL if at the end.
- method `idLinkList<type> *idLinkList::PrevNode( void ) const` Returns the previous node in the list, or NULL if at the beginning.
- method `int idLinkList::Num( void ) const` Returns the number of nodes in the list.
- method `type *idLinkList::Next( void ) const` Returns the next object in the list, or NULL if at the end.
- method `type *idLinkList::Owner( void ) const` Gets the object that is associated with this node.
- method `type *idLinkList::Prev( void ) const` Returns the previous object in the list, or NULL if at the beginning.
- method `void idLinkList::AddToEnd( idLinkList<type> &node )` Adds node at the end of the list
- method `void idLinkList::AddToFront( idLinkList<type> &node )` Adds node at the beginning of the list
- method `void idLinkList::Clear( void )` If node is the head of the list, clears the list. Otherwise it just removes the node from the list.
- method `void idLinkList::InsertAfter( idLinkList<type> &node )` Places the node after the existing node in the list. If the existing node is the head, then the new node is placed at the beginning of the list.
- method `void idLinkList::InsertBefore( idLinkList<type> &node )` Places the node before the existing node in the list. If the existing node is the head, then the new node is placed at the end of the list.
- method `void idLinkList::Remove( void )` Removes node from list
- method `void idLinkList::SetOwner( type *object )` Sets the object that this node is associated with.
- member `idLinkList<type> *idLinkList::head`
- member `idLinkList<type> *idLinkList::next`
- member `idLinkList<type> *idLinkList::prev`
- member `type *idLinkList::owner`

## neo/idlib/containers/List.h

- function `int idListSortCompare( const type *a, const type *b )`
- function `type *idListNewElement( void )` idListNewElement&lt;type>
- function `void idSwap( type &a, type &b )` idSwap&lt;type>
- class `class idList`
- typedef `typedef int (const type *, const type *) idList::cmp_t`
- typedef `typedef type () idList::new_t`
- method `bool idList::Remove( const type &obj )` Removes the element if it is found within the list and moves all data following the element down to fill in the gap. The number of elements in the list is reduced by one. Returns false if the data is not found in the list. Note that the element is not destroyed, so any memory used by it may not be freed until the destruction of the list.
- method `bool idList::RemoveIndex( int index )` Removes the element at the specified index and moves all data following the element down to fill in the gap. The number of elements in the list is reduced by one. Returns false if the index is outside the bounds of the list. Note that the element is not destroyed, so any memory used by it may not be freed until the destruction of the list.
- method `const type &idList::operator[]( int index ) const` const Access operator. Index must be within range or an assert will be issued in debug builds. Release builds do no range checking.
- method `const type *idList::Ptr( void ) const` Returns a pointer to the begining of the array. Useful for iterating through the list in loops. Note: may return NULL if the list is empty. FIXME: Create an iterator template for this kind of thing.
- method `const type *idList::begin( void ) const`
- method `const type *idList::end( void ) const`
- method `idList::idList<type>( const idList<type> &other )` idList&lt;type>::idList( const idList&lt;type> &other )
- method `idList::idList<type>( int newgranularity )` idList&lt;type>::idList( int )
- method `idList::~idList<type>( void )`
- method `idList<type> &idList::operator=( const idList<type> &other )` Copies the contents and size attributes of another list.
- method `int idList::AddUnique( const type &obj )` Adds the data to the list if it doesn't already exist. Returns the index of the data in the list.
- method `int idList::Append( const idList<type> &other )` adds the other list to this one Returns the size of the new combined list
- method `int idList::Append( const type &obj )` Increases the size of the list by one element and copies the supplied data into it. Returns the index of the new element.
- method `int idList::FindIndex( const type &obj ) const` Searches for the specified data in the list and returns it's index. Returns -1 if the data is not found.
- method `int idList::FindNull( void ) const` Searches for a NULL pointer in the list. Returns -1 if NULL is not found. NOTE: This function can only be called on lists containing pointers. Calling it on non-pointer lists will cause a compiler error.
- method `int idList::GetGranularity( void ) const` Get the current granularity.
- method `int idList::IndexOf( const type *obj ) const` Takes a pointer to an element in the list and returns the index of the element. This is NOT a guarantee that the object is really in the list. Function will assert in debug builds if pointer is outside the bounds of the list, but remains silent in release builds.
- method `int idList::Insert( const type &obj, int index )` Increases the size of the list by at leat one element if necessary and inserts the supplied data into it. Returns the index of the new element.
- method `int idList::Num( void ) const` Returns the number of elements currently contained in the list. Note that this is NOT an indication of the memory allocated.
- method `int idList::NumAllocated( void ) const` Returns the number of elements currently allocated for.
- method `size_t idList::Allocated( void ) const` return total memory allocated for the list in bytes, but doesn't take into account additional memory allocated by type
- method `size_t idList::MemoryUsed( void ) const` returns size of the used elements in the list
- method `size_t idList::Size( void ) const` return total size of list in bytes, but doesn't take into account additional memory allocated by type
- method `type &idList::Alloc( void )` Returns a reference to a new data element at the end of the list.
- method `type &idList::operator[]( int index )` Access operator. Index must be within range or an assert will be issued in debug builds. Release builds do no range checking.
- method `type *idList::Find( const type &obj ) const` Searches for the specified data in the list and returns it's address. Returns NULL if the data is not found.
- method `type *idList::Ptr( void )` Returns a pointer to the begining of the array. Useful for iterating through the list in loops. Note: may return NULL if the list is empty. FIXME: Create an iterator template for this kind of thing.
- method `type *idList::begin( void )` and end allow using C++11 for(ElemType& e : myIdlist) { ... }
- method `type *idList::end( void )`
- method `void idList::AssureSize( int newSize )` assure list has given number of elements, but leave them uninitialized
- method `void idList::AssureSize( int newSize, const type &initValue )` Makes sure the list has at least the given number of elements and initialize any elements not yet initialized.
- method `void idList::AssureSizeAlloc( int newSize, new_t *allocator )` Makes sure the list has at least the given number of elements and allocates any elements using the allocator. NOTE: This function can only be called on lists containing pointers. Calling it on non-pointer lists will cause a compiler error.
- method `void idList::Clear( void )` Frees up the memory allocated by the list. Assumes that type automatically handles freeing up memory.
- method `void idList::Condense( void )` Resizes the array to exactly the number of elements it contains or frees up memory if empty.
- method `void idList::DeleteContents( bool clear )` Calls the destructor of all elements in the list. Conditionally frees up memory used by the list. Note that this only works on lists containing pointers to objects and will cause a compiler error if called with non-pointers. Since the list was not responsible for allocating the object, it has no information on whether the object still exists or not, so care must be taken to ensure that the ...
- method `void idList::Resize( int newsize )` resizes list to the given number of elements
- method `void idList::Resize( int newsize, int newgranularity )` Allocates memory for the amount of elements requested while keeping the contents intact. Contents are copied using their = operator so that data is correnctly instantiated.
- method `void idList::SetGranularity( int newgranularity )` Sets the base size of the array and resizes the array to match.
- method `void idList::SetNum( int newnum, bool resize )` set number of elements in list and resize to exactly this number if necessary
- method `void idList::Sort( cmp_t *compare )` Performs a qsort on the list using the supplied comparison function. Note that the data is merely moved around the list, so any pointers to data within the list may no longer be valid.
- method `void idList::SortSubSection( int startIndex, int endIndex, cmp_t *compare )` Sorts a subsection of the list.
- method `void idList::Swap( idList<type> &other )` Swaps the contents of two lists
- member `int idList::granularity`
- member `int idList::num`
- member `int idList::size`
- member `type *idList::list`

## neo/idlib/containers/PlaneSet.h

- class `class idPlaneSet : idList<idPlane>` Plane Set
- method `int idPlaneSet::FindPlane( const idPlane &plane, const float normalEps, const float distEps )`
- method `void idPlaneSet::Clear( void )`
- member `idHashIndex idPlaneSet::hash`

## neo/idlib/containers/Queue.h

- macro `#define QUEUE_NEXT_PTR( element )`
- macro `#define idQueue( type, next )` Queue template
- class `class idQueueTemplate`
- method `idQueueTemplate::idQueueTemplate<type, nextOffset>( void )`
- method `type *idQueueTemplate::Get( void )`
- method `void idQueueTemplate::Add( type *element )`
- member `type *idQueueTemplate::first`
- member `type *idQueueTemplate::last`

## neo/idlib/containers/Stack.h

- macro `#define STACK_NEXT_PTR( element )`
- macro `#define idStack( type, next )` Stack template
- class `class idStackTemplate`
- method `idStackTemplate::idStackTemplate<type, nextOffset>( void )`
- method `type *idStackTemplate::Get( void )`
- method `void idStackTemplate::Add( type *element )`
- member `type *idStackTemplate::bottom`
- member `type *idStackTemplate::top`

## neo/idlib/containers/StaticList.h

- class `class idStaticList` Static list template A non-growing, memset-able list using no memory allocation.
- method `bool idStaticList::Remove( const type &obj )` idStaticList&lt;type,size>::Remove Removes the element if it is found within the list and moves all data following the element down to fill in the gap. The number of elements in the list is reduced by one. Returns false if the data is not found in the list. Note that the element is not destroyed, so any memory used by it may not be freed until the destruction of the list.
- method `bool idStaticList::RemoveIndex( int index )` idStaticList&lt;type,size>::RemoveIndex Removes the element at the specified index and moves all data following the element down to fill in the gap. The number of elements in the list is reduced by one. Returns false if the index is outside the bounds of the list. Note that the element is not destroyed, so any memory used by it may not be freed until the destruction of the list.
- method `const type &idStaticList::operator[]( int index ) const` idStaticList&lt;type,size>::operator[] const Access operator. Index must be within range or an assert will be issued in debug builds. Release builds do no range checking.
- method `const type *idStaticList::Ptr( void ) const` idStaticList&lt;type,size>::Ptr Returns a pointer to the begining of the array. Useful for iterating through the list in loops. Note: may return NULL if the list is empty. FIXME: Create an iterator template for this kind of thing.
- method `idStaticList::idStaticList<type, size>( const idStaticList<type, size> &other )` idStaticList&lt;type,size>::idStaticList( const idStaticList&lt;type,size> &other )
- method `idStaticList::idStaticList<type, size>( void )` idStaticList&lt;type,size>::idStaticList()
- method `idStaticList::~idStaticList<type, size>( void )` idStaticList&lt;type,size>::~idStaticList&lt;type,size>
- method `int idStaticList::AddUnique( const type &obj )` idStaticList&lt;type,size>::AddUnique Adds the data to the list if it doesn't already exist. Returns the index of the data in the list.
- method `int idStaticList::Append( const idStaticList<type, size> &other )` idStaticList&lt;type,size>::Append adds the other list to this one Returns the size of the new combined list
- method `int idStaticList::Append( const type &obj )` idStaticList&lt;type,size>::Append Increases the size of the list by one element and copies the supplied data into it. Returns the index of the new element, or -1 when list is full.
- method `int idStaticList::FindIndex( const type &obj ) const` idStaticList&lt;type,size>::FindIndex Searches for the specified data in the list and returns it's index. Returns -1 if the data is not found.
- method `int idStaticList::FindNull( void ) const` idStaticList&lt;type,size>::FindNull Searches for a NULL pointer in the list. Returns -1 if NULL is not found. NOTE: This function can only be called on lists containing pointers. Calling it on non-pointer lists will cause a compiler error.
- method `int idStaticList::IndexOf( const type *obj ) const` idStaticList&lt;type,size>::IndexOf Takes a pointer to an element in the list and returns the index of the element. This is NOT a guarantee that the object is really in the list. Function will assert in debug builds if pointer is outside the bounds of the list, but remains silent in release builds.
- method `int idStaticList::Insert( const type &obj, int index )` idStaticList&lt;type,size>::Insert Increases the size of the list by at leat one element if necessary and inserts the supplied data into it. Returns the index of the new element, or -1 when list is full.
- method `int idStaticList::Max( void ) const` idStaticList&lt;type,size>::Num Returns the maximum number of elements in the list.
- method `int idStaticList::Num( void ) const` idStaticList&lt;type,size>::Num Returns the number of elements currently contained in the list.
- method `size_t idStaticList::Allocated( void ) const` returns total size of allocated memory
- method `size_t idStaticList::MemoryUsed( void ) const` returns size of the used elements in the list
- method `size_t idStaticList::Size( void ) const` returns total size of allocated memory including size of list type
- method `type &idStaticList::operator[]( int index )` idStaticList&lt;type,size>::operator[] Access operator. Index must be within range or an assert will be issued in debug builds. Release builds do no range checking.
- method `type *idStaticList::Alloc( void )` idStaticList&lt;type,size>::Alloc Returns a pointer to a new data element at the end of the list.
- method `type *idStaticList::Find( const type &obj ) const` idStaticList&lt;type,size>::Find Searches for the specified data in the list and returns it's address. Returns NULL if the data is not found.
- method `type *idStaticList::Ptr( void )` idStaticList&lt;type,size>::Ptr Returns a pointer to the begining of the array. Useful for iterating through the list in loops. Note: may return NULL if the list is empty. FIXME: Create an iterator template for this kind of thing.
- method `void idStaticList::Clear( void )` idStaticList&lt;type,size>::Clear Sets the number of elements in the list to 0. Assumes that type automatically handles freeing up memory.
- method `void idStaticList::DeleteContents( bool clear )` idStaticList&lt;type,size>::DeleteContents Calls the destructor of all elements in the list. Conditionally frees up memory used by the list. Note that this only works on lists containing pointers to objects and will cause a compiler error if called with non-pointers. Since the list was not responsible for allocating the object, it has no information on whether the object still exists or not, so ...
- method `void idStaticList::SetNum( int newnum )` idStaticList&lt;type,size>::SetNum Set number of elements in list.
- method `void idStaticList::Swap( idStaticList<type, size> &other )` idStaticList&lt;type,size>::Swap Swaps the contents of two lists
- member `int idStaticList::num`
- member `type[size] idStaticList::list`

## neo/idlib/containers/StrList.h

- typedef `typedef idList<idStr *> idStrPtrList`
- typedef `typedef idList<idStr> idStrList`
- typedef `typedef idStr *idStrPtr`
- function `int idListSortCompare( const idStrPtr *a, const idStrPtr *b )` idListSortCompare&lt;idStrPtr> Compares two pointers to strings. Used to sort a list of string pointers alphabetically in idList&lt;idStr>::Sort.
- function `int idListSortComparePaths( const idStrPtr *a, const idStrPtr *b )` Compares two pointers to strings. Used to sort a list of string pointers alphabetically in idList&lt;idStr>::Sort.
- function `void idStrListSortPaths( idStrList &list )` Sorts the list of path strings alphabetically and makes sure folders come first.
- method `size_t idList::Size( void ) const`
- method `void idList::Sort( cmp_t *compare )` Sorts the list of strings alphabetically. Creates a list of pointers to the actual strings and sorts the pointer list. Then copies the strings into another list using the ordered list of pointers.
- method `void idList::SortSubSection( int startIndex, int endIndex, cmp_t *compare )` Sorts a subsection of the list of strings alphabetically.

## neo/idlib/containers/StrPool.h

- class `class idPoolStr : idStr`
- method `const idStrPool *idPoolStr::GetPool( void ) const` returns a pointer to the pool this string was allocated from
- method `idPoolStr::idPoolStr( void )`
- method `idPoolStr::~idPoolStr( void )`
- method `size_t idPoolStr::Allocated( void ) const` returns total size of allocated memory
- method `size_t idPoolStr::Size( void ) const` returns total size of allocated memory including size of string pool type
- member `idStrPool *idPoolStr::pool`
- member `int idPoolStr::numUsers`
- class `class idStrPool`
- method `const idPoolStr *idStrPool::AllocString( const char *string )`
- method `const idPoolStr *idStrPool::CopyString( const idPoolStr *poolStr )`
- method `const idPoolStr *idStrPool::operator[]( int index ) const`
- method `idStrPool::idStrPool( void )`
- method `int idStrPool::Num( void ) const`
- method `size_t idStrPool::Allocated( void ) const`
- method `size_t idStrPool::Size( void ) const`
- method `void idStrPool::Clear( void )`
- method `void idStrPool::FreeString( const idPoolStr *poolStr )`
- method `void idStrPool::SetCaseSensitive( bool caseSensitive )`
- member `bool idStrPool::caseSensitive`
- member `idHashIndex idStrPool::poolHash`
- member `idList<idPoolStr *> idStrPool::pool`

## neo/idlib/containers/UnionFind.h (ours)

- function `int UnionFind_Root( list_t &parent, int i )` The item that stands for the whole group. Shortens the way there for the next time.

## neo/idlib/containers/VectorSet.h

- class `class idVectorSet : idList<type>` Vector Set Creates a set of vectors without duplicates.
- method `idVectorSet::idVectorSet<type, dimension>( const type &mins, const type &maxs, const int boxHashSize, const int initialSize )`
- method `idVectorSet::idVectorSet<type, dimension>( void )`
- method `int idVectorSet::FindVector( const type &v, const float epsilon )`
- method `size_t idVectorSet::Allocated( void ) const` returns total size of allocated memory
- method `size_t idVectorSet::Size( void ) const` returns total size of allocated memory including size of type
- method `void idVectorSet::Clear( void )`
- method `void idVectorSet::Init( const type &mins, const type &maxs, const int boxHashSize, const int initialSize )`
- method `void idVectorSet::ResizeIndex( const int newSize )`
- member `float[dimension] idVectorSet::boxHalfSize`
- member `float[dimension] idVectorSet::boxInvSize`
- member `idHashIndex idVectorSet::hash`
- member `int idVectorSet::boxHashSize`
- member `type idVectorSet::maxs`
- member `type idVectorSet::mins`
- class `class idVectorSubset` Vector Subset Creates a subset without duplicates from an existing list with vectors.
- method `idVectorSubset::idVectorSubset<type, dimension>( const type &mins, const type &maxs, const int boxHashSize, const int initialSize )`
- method `idVectorSubset::idVectorSubset<type, dimension>( void )`
- method `int idVectorSubset::FindVector( const type *vectorList, const int vectorNum, const float epsilon )` returns either vectorNum or an index to a previously found vector
- method `size_t idVectorSubset::Allocated( void ) const` returns total size of allocated memory
- method `size_t idVectorSubset::Size( void ) const` returns total size of allocated memory including size of type
- method `void idVectorSubset::Clear( void )`
- method `void idVectorSubset::Init( const type &mins, const type &maxs, const int boxHashSize, const int initialSize )`
- member `float[dimension] idVectorSubset::boxHalfSize`
- member `float[dimension] idVectorSubset::boxInvSize`
- member `idHashIndex idVectorSubset::hash`
- member `int idVectorSubset::boxHashSize`
- member `type idVectorSubset::maxs`
- member `type idVectorSubset::mins`
