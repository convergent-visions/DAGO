/** An incoming edge: which node it comes from, and its index in `flatLinks`. */
type ParentEdge = {
  parent: number;
  edgeIndex: number;
};

/**
 * Reverse adjacency: node index -> its incoming edges. Nodes with no parents
 * are absent rather than mapped to an empty array, so callers must treat a
 * missing key as "this is a root".
 */
export type ParentsByNode = Map<number, ParentEdge[]>;

/**
 * Splits the direct neighbours of `selectedIndices` into parents (edge points
 * at a selected node) and children (edge leaves one).
 *
 * `flatLinks` is a flat source/target pair list, so this is a full O(E) scan on
 * every call, with no index built. It runs on every selection, search change
 * and result-card hover, which is the dominant cost of recolouring a large
 * graph. Note the `else if`: an edge between two selected nodes counts only as
 * a parent edge.
 */
export const computeParentsChildren = (
  selectedIndices: number[],
  flatLinks: Float32Array
) => {
  const parents: number[] = [];
  const children: number[] = [];
  const selectedSet = new Set<number>(selectedIndices);

  for (let i = 0; i < flatLinks.length; i += 2) {
    const source = flatLinks[i];
    const target = flatLinks[i + 1];

    if (selectedSet.has(target)) parents.push(source);
    else if (selectedSet.has(source)) children.push(target);
  }

  return { parents, children };
};

/**
 * Builds the reverse adjacency index in one O(E) pass. Callers memoize this per
 * `links` array, since every path query reuses the same index.
 */
export const buildParentsByNode = (
  flatLinks: Float32Array
): ParentsByNode => {
  const parentsByNode: ParentsByNode = new Map();

  for (let i = 0; i < flatLinks.length; i += 2) {
    const source = flatLinks[i];
    const target = flatLinks[i + 1];
    const edgeIndex = i / 2;

    const parents = parentsByNode.get(target) ?? [];

    parents.push({
      parent: source,
      edgeIndex,
    });

    parentsByNode.set(target, parents);
  }

  return parentsByNode;
};

/**
 * Finds a shortest path from `startNode` up to a root, following edges
 * backwards, and returns the nodes and edge indices along it.
 *
 * Breadth-first, so the root it reaches is the fewest hops away when a node has
 * several ancestors; it stops at the first parentless node it dequeues. O(V+E)
 * in the worst case, bounded by the ancestor subgraph in practice. Returns two
 * empty sets when no root is reachable, which in a well-formed DAG only happens
 * if every ancestor was already visited, i.e. the graph has a cycle.
 */
export const computeShortestPathToRoot = (
  startNode: number,
  parentsByNode: ParentsByNode
) => {
  const queue: number[] = [startNode];
  let head = 0;

  const visited = new Set<number>([startNode]);

  const previous = new Map<
    number,
    { child: number; edgeIndex: number }
  >();

  let root: number | null = null;

  while (head < queue.length) {
    const current = queue[head++];
    const parents = parentsByNode.get(current) ?? [];

    if (parents.length === 0) {
      root = current;
      break;
    }

    for (const { parent, edgeIndex } of parents) {
      if (visited.has(parent)) {
        continue;
      }

      visited.add(parent);

      previous.set(parent, {
        child: current,
        edgeIndex,
      });

      queue.push(parent);
    }
  }

  const pathNodes = new Set<number>();
  const pathEdges = new Set<number>();

  if (root === null) {
    return { pathNodes, pathEdges };
  }

  let current = root;
  pathNodes.add(current);

  while (current !== startNode) {
    const step = previous.get(current);

    if (!step) {
      break;
    }

    pathEdges.add(step.edgeIndex);
    pathNodes.add(step.child);

    current = step.child;
  }

  return { pathNodes, pathEdges };
};