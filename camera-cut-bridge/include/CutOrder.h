#pragma once
#include <string>

// Reorders the cut objects of a Corel absolute, semicolon-delimited HPGL
// export in page coordinates: rows from bottom to top, alternating
// left-to-right and right-to-left. Open single-stroke objects may be reversed
// to start at the end nearer the knife. Shapes nested inside a closed shape
// are cut before it. A combined object's subpaths are ordered as separate
// objects on the same pen. Guide blocks and pens stay unchanged.
// Returns true only when the order changed; otherwise output equals input.
bool CorelOrderCuts(const std::string &input, std::string &output);

// Only removes PD commands within individual Corel artwork strokes.
// A zero tolerance permits duplicate and forward-collinear moves only.
struct NodeStats { size_t before = 0, removed = 0; };
bool CorelReduceNodes(const std::string &input, std::string &output, int tolerance, NodeStats &stats);
