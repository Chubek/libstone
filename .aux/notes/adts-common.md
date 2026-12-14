Let's explore common and some lesser-common Abstract Data Types (ADTs) used in programming. It's important to remember that ADTs define *what* data does and the operations that can be performed on it, independent of *how* it's implemented.

### Common ADTs

These are fundamental and widely used across almost all programming paradigms.

1.  **List (or Sequence)**
    * **Description:** An ordered collection of elements. Elements can be added, removed, and accessed by position.
    * **Common Operations:** `add(element, position)`, `remove(position)`, `get(position)`, `set(element, position)`, `size()`, `isEmpty()`.
    * **Implementations:** Array (dynamic array like `std::vector` or `ArrayList`), Linked List (Singly, Doubly, Circular).

2.  **Stack**
    * **Description:** A LIFO (Last-In, First-Out) collection of elements.
    * **Common Operations:** `push(element)`, `pop()`, `peek()`, `isEmpty()`, `size()`.
    * **Implementations:** Array, Linked List.

3.  **Queue**
    * **Description:** A FIFO (First-In, First-Out) collection of elements.
    * **Common Operations:** `enqueue(element)`, `dequeue()`, `front()`, `isEmpty()`, `size()`.
    * **Implementations:** Array (circular array), Linked List.

4.  **Set**
    * **Description:** An unordered collection of unique elements. Duplicates are not allowed.
    * **Common Operations:** `add(element)`, `remove(element)`, `contains(element)`, `size()`, `union(set)`, `intersection(set)`, `difference(set)`.
    * **Implementations:** Hash Table, Balanced Binary Search Tree (like Red-Black Tree or AVL Tree), Bitset.

5.  **Map (or Dictionary, Associative Array)**
    * **Description:** A collection of key-value pairs, where each key is unique and maps to a specific value.
    * **Common Operations:** `put(key, value)`, `get(key)`, `remove(key)`, `containsKey(key)`, `size()`, `keys()`, `values()`.
    * **Implementations:** Hash Table, Balanced Binary Search Tree.

6.  **Graph**
    * **Description:** A collection of nodes (vertices) and connections (edges) between them. Can be directed or undirected, weighted or unweighted.
    * **Common Operations:** `addVertex(vertex)`, `addEdge(vertex1, vertex2, weight)`, `removeVertex(vertex)`, `removeEdge(vertex1, vertex2)`, `getNeighbors(vertex)`, `hasEdge(vertex1, vertex2)`.
    * **Implementations:** Adjacency Matrix, Adjacency List.

7.  **Tree**
    * **Description:** A hierarchical data structure consisting of nodes connected by edges, with a single root node.
    * **Common Operations:** `addNode(parent, child)`, `removeNode(node)`, `traverse(order)`, `find(value)`.
    * **Implementations:** Linked Nodes (for various tree types).
    * **Specific Tree ADTs:**
        * **Binary Tree:** Each node has at most two children.
        * **Binary Search Tree (BST):** A binary tree where the left child is less than the parent and the right child is greater.
        * **Heap (Priority Queue):** A tree-based data structure that satisfies the heap property (parent is always greater/smaller than its children).
        * **Trie (Prefix Tree):** A tree structure used for efficient retrieval of keys in a dataset of strings.

### Lesser Common (or More Specialized) ADTs

These are used in more specific domains or for particular performance characteristics.

1.  **Deque (Double-Ended Queue)**
    * **Description:** A queue that allows elements to be added or removed from both the front and the back.
    * **Common Operations:** `addFront()`, `addBack()`, `removeFront()`, `removeBack()`, `peekFront()`, `peekBack()`.
    * **Implementations:** Doubly Linked List, Dynamic Array.

2.  **Priority Queue**
    * **Description:** An ADT that provides elements in a specific order (e.g., smallest first, largest first), typically based on their priority.
    * **Common Operations:** `insert(element, priority)`, `extractMin()`, `peekMin()`, `changePriority()`.
    * **Implementations:** Heap (most common), Unsorted List/Array, Sorted List/Array.

3.  **Disjoint Set (Union-Find Data Structure)**
    * **Description:** Manages a collection of disjoint (non-overlapping) sets.
    * **Common Operations:** `makeSet(element)`, `find(element)` (returns representative of set), `union(set1, set2)`.
    * **Implementations:** Forest of Trees (with path compression and union by rank/size for optimization).

4.  **Bloom Filter**
    * **Description:** A probabilistic data structure used to test whether an element is a member of a set. Can have false positives but no false negatives.
    * **Common Operations:** `add(element)`, `contains(element)`.
    * **Implementations:** Bit array, hash functions.

5.  **Skip List**
    * **Description:** A probabilistic data structure that allows elements to be efficiently searched, inserted, and deleted, comparable to a balanced binary search tree but simpler to implement.
    * **Common Operations:** `insert()`, `delete()`, `search()`.
    * **Implementations:** Multiple linked lists with increasing "levels" of shortcuts.

6.  **Interval Tree / Segment Tree**
    * **Description:** Tree-based data structures used for efficiently querying ranges or intervals.
    * **Common Operations:** `addInterval()`, `queryOverlappingIntervals()`, `queryPointInIntervals()`.
    * **Implementations:** Specialized tree structures.

7.  **Splay Tree**
    * **Description:** A self-adjusting binary search tree that automatically moves frequently accessed nodes closer to the root, optimizing performance for skewed access patterns.
    * **Common Operations:** `insert()`, `delete()`, `search()`.
    * **Implementations:** Binary Search Tree with splay operations.

8.  **Fibonacci Heap**
    * **Description:** A collection of heaps that offers better amortized time complexity for certain operations compared to binary heaps, particularly for decrease-key and merge operations. Used in some graph algorithms (e.g., Dijkstra's, Prim's).
    * **Common Operations:** `insert()`, `minimum()`, `extractMin()`, `decreaseKey()`, `meld()`.
    * **Implementations:** Forest of rooted trees.

9.  **Concurrent/Thread-Safe ADTs**
    * **Description:** Versions of common ADTs designed to be safely accessed by multiple threads simultaneously.
    * **Examples:** Concurrent Queue, Concurrent Map, Concurrent List.
    * **Implementations:** Using mutexes, semaphores, atomic operations, or lock-free algorithms.

### Why ADTs are Important

* **Abstraction:** They allow programmers to think about data in terms of its behavior rather than its implementation details.
* **Modularity:** Code becomes more organized and easier to manage.
* **Reusability:** The same ADT can be implemented in different ways, but its interface remains consistent.
* **Flexibility:** You can swap out one implementation for another without affecting the rest of the code as long as the interface is maintained.
* **Correctness:** Clearly defined operations and behaviors help ensure that the data type behaves as expected.
