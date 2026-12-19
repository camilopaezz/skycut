#include "CutOrder.h"
#include "PltGuides.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {
struct Point { long long x, y; };
// One PU/PD command. lead is the whitespace before it; coords is the source
// "x y" text, reused verbatim when the point moves to another command slot.
struct Move { std::string lead, coords; bool down; Point p; size_t begin, end; };
struct Block {
    std::string head; // "LT;" and "SPn;" tokens exactly as exported
    size_t rawBegin = 0, rawEnd = 0; // the block's exported bytes, for fixed blocks
    int pen = -1;
    std::vector<Move> moves;
    long long minX = 0, minY = 0, maxX = 0, maxY = 0;
    bool closed = false;     // every subpath ends where it starts
    bool reversible = false; // one open stroke
    bool rotatable = false;  // one closed stroke with at least three corners
    bool fixed = false;      // bridge guide or pen-3 mark: never moved or split
};
struct Placement { size_t block; bool reverse; size_t rotate; };
// Corel manual registration marks use pen 3; they are never reordered.
const int kMarkPen = 3;

const char *const kSpace = " \t\r\n";
bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

bool ParseInt(const std::string &s, size_t &i, long long &v) {
    bool negative = i < s.size() && s[i] == '-';
    if (negative) ++i;
    size_t digits = i;
    long long n = 0;
    while (i < s.size() && std::isdigit((unsigned char)s[i]) && i - digits < 8) n = n * 10 + (s[i++] - '0');
    if (i == digits || (i < s.size() && std::isdigit((unsigned char)s[i]))) return false;
    v = negative ? -n : n;
    return true;
}
// Accepts "PUx y" / "PDx,y", matching the Corel converter's move syntax.
bool ParseMove(const std::string &body, Move &m) {
    if (body.size() < 3 || body[0] != 'P' || (body[1] != 'U' && body[1] != 'D')) return false;
    size_t i = 2;
    if (!ParseInt(body, i, m.p.x)) return false;
    size_t sep = i;
    while (i < body.size() && (body[i] == ' ' || body[i] == ',')) ++i;
    if (i == sep || !ParseInt(body, i, m.p.y) || i != body.size()) return false;
    m.down = body[1] == 'D';
    m.coords = body.substr(2);
    return true;
}
bool ParsePen(const std::string &body, int &pen) {
    if (body.size() < 3 || body.size() > 5 || body[0] != 'S' || body[1] != 'P') return false;
    for (size_t i = 2; i < body.size(); ++i)
        if (!std::isdigit((unsigned char)body[i])) return false;
    pen = std::atoi(body.c_str() + 2);
    return true;
}
// Settings Corel writes before the first object: VSn,p  PWn,p  WU0.
bool IsSetting(const std::string &body) {
    if (body == "WU0") return true;
    if (body.size() < 5 || (body.compare(0, 2, "VS") && body.compare(0, 2, "PW"))) return false;
    size_t comma = body.find(',');
    if (comma == std::string::npos || comma == 2 || body.size() != comma + 2 ||
        body[comma + 1] < '1' || body[comma + 1] > '8') return false;
    for (size_t i = 2, dots = 0; i < comma; ++i)
        if (body[i] == '.' ? ++dots > 1 : !std::isdigit((unsigned char)body[i])) return false;
    return true;
}
bool Same(Point a, Point b) { return a.x == b.x && a.y == b.y; }
Point Midpoint(Point a, Point b) { return {(a.x + b.x) / 2, (a.y + b.y) / 2}; }
long long Distance2(Point a, Point b) {
    long long dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}

void Measure(Block &b) {
    b.minX = b.maxX = b.moves[0].p.x;
    b.minY = b.maxY = b.moves[0].p.y;
    size_t subpaths = 0, start = 0;
    b.closed = true;
    for (size_t i = 0; i < b.moves.size(); ++i) {
        const Point p = b.moves[i].p;
        b.minX = std::min(b.minX, p.x); b.maxX = std::max(b.maxX, p.x);
        b.minY = std::min(b.minY, p.y); b.maxY = std::max(b.maxY, p.y);
        if (!b.moves[i].down) { ++subpaths; start = i; }
        bool last = i + 1 == b.moves.size() || !b.moves[i + 1].down;
        if (last && (i == start || !Same(b.moves[start].p, p))) b.closed = false;
    }
    // Guide blocks may hold several subpaths; they are never moved.
    if (b.moves.size() < 2) b.closed = false;
    if (subpaths != 1 || b.moves.size() < 2) return;
    b.reversible = !b.closed;
    b.rotatable = b.closed && b.moves.size() >= 4;
}

class Orderer {
public:
    Orderer(const std::vector<Block> &blocks, const std::vector<size_t> &ids)
        : blocks_(blocks), ids_(ids), children_(blocks.size()),
          parents_(blocks.size(), blocks.size()) {
        // Cut shapes nested inside a closed shape before that shape, so an
        // enclosing outline never frees material whose details are uncut.
        // The parent is the smallest enclosing closed shape on the same pen.
        // Closed shapes are indexed by the grid cells their boxes cover. A
        // shape enclosing c covers c's bottom-left corner, so only that
        // corner's cell holds candidates, in the same order as ids.
        long long x0 = blocks[ids[0]].minX, y0 = blocks[ids[0]].minY;
        long long x1 = blocks[ids[0]].maxX, y1 = blocks[ids[0]].maxY;
        for (size_t id : ids) {
            x0 = std::min(x0, blocks[id].minX); y0 = std::min(y0, blocks[id].minY);
            x1 = std::max(x1, blocks[id].maxX); y1 = std::max(y1, blocks[id].maxY);
        }
        // About one cell per shape, shaped like the artwork.
        const double cells = (double)ids.size(), w = (double)(x1 - x0 + 1), h = (double)(y1 - y0 + 1);
        const long long cols = std::max(1LL, std::min((long long)cells, (long long)std::sqrt(cells * w / h)));
        const long long rows = std::max(1LL, std::min((long long)cells, (long long)(cells / cols)));
        const long long cellW = (x1 - x0) / cols + 1, cellH = (y1 - y0) / rows + 1;
        // Shapes spanning many cells (outlines) go in one list checked for
        // every shape, which bounds the grid's memory.
        std::vector<std::vector<size_t> > grid((size_t)(cols * rows));
        std::vector<size_t> large;
        for (size_t p : ids) {
            const Block &b = blocks[p];
            if (!b.closed) continue;
            const long long gx0 = (b.minX - x0) / cellW, gx1 = (b.maxX - x0) / cellW;
            const long long gy0 = (b.minY - y0) / cellH, gy1 = (b.maxY - y0) / cellH;
            if ((gx1 - gx0 + 1) * (gy1 - gy0 + 1) > 16) { large.push_back(p); continue; }
            for (long long gy = gy0; gy <= gy1; ++gy)
                for (long long gx = gx0; gx <= gx1; ++gx)
                    grid[(size_t)(gy * cols + gx)].push_back(p);
        }
        for (size_t c : ids) {
            size_t parent = blocks.size();
            const long long gx = (blocks[c].minX - x0) / cellW, gy = (blocks[c].minY - y0) / cellH;
            const std::vector<size_t> &cell = grid[(size_t)(gy * cols + gx)];
            // ids ascend, so merging both lists by index visits candidates in
            // the same order as a scan of ids.
            for (size_t a = 0, l = 0; a < cell.size() || l < large.size();) {
                size_t p = l == large.size() || (a < cell.size() && cell[a] < large[l])
                               ? cell[a++] : large[l++];
                if (p == c || !Contains(p, c)) continue;
                if (parent == blocks.size() || Contains(parent, p)) parent = p;
            }
            parents_[c] = parent;
            if (parent != blocks.size()) children_[parent].push_back(c);
        }
        // Placing a shape can place its enclosing shapes; bound that chain.
        for (size_t c : ids) {
            size_t depth = 0;
            for (size_t p = parents_[c]; p != blocks.size() && ok_; p = parents_[p])
                if (++depth > 256) ok_ = false;
        }
    }
    bool Ok() const { return ok_; }

    // Rows from bottom to top, alternating direction and starting from the
    // side nearer the knife. Rows hold only innermost shapes and span one
    // typical shape height (the median innermost height) from the row's
    // first centre, so a tall outline never turns its whole contents into
    // one column. Each enclosing shape is cut as soon as the last shape
    // inside it is done.
    void Run(Point &pos, std::vector<Placement> &out) {
        std::vector<size_t> leaves;
        std::vector<long long> heights;
        for (size_t id : ids_) {
            if (!children_[id].empty()) continue;
            leaves.push_back(id);
            heights.push_back(blocks_[id].maxY - blocks_[id].minY);
        }
        std::sort(heights.begin(), heights.end());
        const size_t n = heights.size();
        const double band = n % 2 ? (double)heights[n / 2]
                                   : (heights[n / 2 - 1] + heights[n / 2]) / 2.0;
        std::sort(leaves.begin(), leaves.end(), [&](size_t a, size_t b) {
            long long ya = blocks_[a].minY + blocks_[a].maxY, yb = blocks_[b].minY + blocks_[b].maxY;
            if (ya != yb) return ya < yb;
            long long xa = blocks_[a].minX + blocks_[a].maxX, xb = blocks_[b].minX + blocks_[b].maxX;
            if (xa != xb) return xa < xb;
            return a < b;
        });
        std::vector<std::vector<size_t> > rows;
        double rowStart = 0;
        for (size_t id : leaves) {
            double cy = (blocks_[id].minY + blocks_[id].maxY) / 2.0;
            if (rows.empty() || cy - rowStart > band) {
                rows.push_back(std::vector<size_t>());
                rowStart = cy;
            }
            rows.back().push_back(id);
        }
        long long left = blocks_[ids_[0]].minX, right = blocks_[ids_[0]].maxX;
        for (size_t id : ids_) {
            left = std::min(left, blocks_[id].minX);
            right = std::max(right, blocks_[id].maxX);
        }
        bool leftToRight = std::llabs(pos.x - left) <= std::llabs(pos.x - right);
        remaining_.assign(blocks_.size(), 0);
        for (size_t id : ids_) remaining_[id] = children_[id].size();
        for (auto &row : rows) {
            std::sort(row.begin(), row.end(), [&](size_t a, size_t b) {
                long long ca = blocks_[a].minX + blocks_[a].maxX;
                long long cb = blocks_[b].minX + blocks_[b].maxX;
                if (ca != cb) return leftToRight ? ca < cb : ca > cb;
                return a < b;
            });
            for (size_t id : row) Place(id, pos, out);
            leftToRight = !leftToRight;
        }
    }

private:
    const std::vector<Block> &blocks_;
    std::vector<size_t> ids_;
    std::vector<std::vector<size_t> > children_;
    std::vector<size_t> parents_, remaining_;
    bool ok_ = true;

    long long Area(size_t i) const {
        const Block &b = blocks_[i];
        return (b.maxX - b.minX) * (b.maxY - b.minY);
    }
    // Bounding-box containment; identical boxes nest by export order only,
    // so duplicates never form a cycle.
    bool Contains(size_t outer, size_t inner) const {
        const Block &o = blocks_[outer], &i = blocks_[inner];
        if (!o.closed || o.minX > i.minX || o.maxX < i.maxX ||
            o.minY > i.minY || o.maxY < i.maxY) return false;
        long long a = Area(outer), b = Area(inner);
        return a > b || (a == b && o.minX == i.minX && o.maxX == i.maxX &&
                         o.minY == i.minY && o.maxY == i.maxY && outer > inner);
    }

    void Place(size_t id, Point &pos, std::vector<Placement> &out) {
        const std::vector<Move> &m = blocks_[id].moves;
        Placement p = {id, false, 0};
        if (blocks_[id].reversible) {
            // Start at the end nearer the knife; ties keep the export direction.
            p.reverse = Distance2(pos, m.back().p) < Distance2(pos, m.front().p);
            pos = p.reverse ? m.front().p : m.back().p;
        } else if (blocks_[id].rotatable) {
            // Same closed outline and winding. Camera Cutter enters a closed
            // shape at the midpoint of its first segment, so choose the
            // segment whose midpoint is nearest the knife.
            Point best = Midpoint(m[0].p, m[1].p);
            for (size_t k = 1; k + 1 < m.size(); ++k) {
                Point mid = Midpoint(m[k].p, m[k + 1].p);
                if (Distance2(pos, mid) < Distance2(pos, best)) { p.rotate = k; best = mid; }
            }
            pos = best;
        } else {
            pos = m.back().p;
        }
        out.push_back(p);
        size_t parent = parents_[id];
        if (parent != blocks_.size() && --remaining_[parent] == 0) Place(parent, pos, out);
    }
};

void Render(const Block &b, const Placement &p, std::string &s) {
    s += b.head;
    const size_t n = b.moves.size();
    for (size_t i = 0; i < n; ++i) {
        size_t from = i;
        if (p.reverse) from = n - 1 - i;
        else if (p.rotate) from = (p.rotate + i) % (n - 1);
        s += b.moves[i].lead;
        s += b.moves[i].down ? "PD" : "PU";
        s += b.moves[from].coords;
        s += ';';
    }
}

bool ParseBlocks(const std::string &input, std::string &header, std::string &trailer,
                 std::vector<Block> &blocks)
{
    if (input.size() > 64 * 1024 * 1024 || input.find('\0') != std::string::npos) return false;
    bool initialized = false, needPen = false;
    size_t offset = 0;
    std::string body;
    Move move;
    while (offset < input.size()) {
        size_t end = input.find(';', offset);
        if (end == std::string::npos) {
            if (input.find_first_not_of(kSpace, offset) != std::string::npos) return false;
            trailer.append(input, offset, std::string::npos);
            break;
        }
        // The token is input[offset, end]; body is it without ';' or the
        // surrounding whitespace.
        const size_t size = end + 1 - offset;
        size_t a = input.find_first_not_of(kSpace, offset), b = end;
        while (b > a && IsSpace(input[b - 1])) --b;
        body.assign(input, a, b - a);
        const size_t start = offset, lead = a - offset;
        offset = end + 1;
        int pen;
        if (!initialized) {
            if (body != "IN") return false;
            initialized = true;
            header.append(input, start, size);
        } else if (!trailer.empty()) {
            // Only a closing pen selection may follow the last object.
            if (!ParsePen(body, pen)) return false;
            trailer.append(input, start, size);
        } else if (body == "LT") {
            if (needPen || (!blocks.empty() && blocks.back().moves.empty())) return false;
            blocks.push_back(Block());
            blocks.back().head.assign(input, start, size);
            blocks.back().rawBegin = start;
            blocks.back().rawEnd = offset;
            needPen = true;
        } else if (blocks.empty()) {
            if (!IsSetting(body)) return false;
            header.append(input, start, size);
        } else if (needPen) {
            if (!ParsePen(body, pen)) return false;
            blocks.back().pen = pen;
            blocks.back().head.append(input, start, size);
            blocks.back().rawEnd = offset;
            needPen = false;
        } else if (ParseMove(body, move)) {
            if (blocks.back().moves.empty() && move.down) return false;
            move.begin = start;
            move.end = offset;
            move.lead.assign(input, start, lead);
            blocks.back().moves.push_back(std::move(move));
            blocks.back().rawEnd = offset;
        } else if (ParsePen(body, pen) && !blocks.back().moves.empty()) {
            trailer.assign(input, start, size);
        } else {
            return false; // Relative moves, arcs, labels, scaling, etc.
        }
    }
    if (blocks.empty() || needPen || blocks.back().moves.empty()) return false;

    // Bridge guides (direction mark, four corners) and pen-3 manual marks
    // are fixed: they stay whole and in their export position, and no
    // object is reordered across them. Guide conversion replaces the frame
    // wherever Corel exported it, so search every block. Five consecutive
    // pen-8 blocks are guides only when they equal, point for point, the
    // strokes guide conversion generates for the frame their corners span.
    for (size_t i = 0; i + 5 <= blocks.size(); ++i) {
        long long left = 0, bottom = 0, right = 0, top = 0;
        bool first = true, shaped = true;
        for (size_t j = i; shaped && j < i + 5; ++j) {
            shaped = blocks[j].pen == 8 && blocks[j].moves.size() == (j == i ? 2u : 3u);
            for (size_t k = 0; shaped && j > i && k < 3; ++k) {
                Point p = blocks[j].moves[k].p;
                if (first) { left = right = p.x; bottom = top = p.y; first = false; }
                left = std::min(left, p.x); right = std::max(right, p.x);
                bottom = std::min(bottom, p.y); top = std::max(top, p.y);
            }
        }
        if (!shaped || right - left <= 800 || top - bottom <= 800) continue;
        const auto strokes = CorelGuideStrokes(int(left), int(bottom), int(right), int(top));
        bool guides = true;
        for (size_t s = 0; guides && s < strokes.size(); ++s)
            for (size_t k = 0; guides && k < strokes[s].size(); ++k) {
                const Move &m = blocks[i + s].moves[k];
                guides = m.down == (k > 0) && m.p.x == strokes[s][k].x && m.p.y == strokes[s][k].y;
            }
        if (!guides) continue;
        for (size_t j = i; j < i + 5; ++j) blocks[j].fixed = true;
        i += 4;
    }
    for (Block &b : blocks)
        if (b.pen == kMarkPen) b.fixed = true;

    return true;
}

// Split at sharp turns first. The remaining spans use an iterative
// Douglas-Peucker pass with a monotonic projection check to keep backtracking.
bool Corner(Point a, Point b, Point c)
{
    const long long dot = (b.x-a.x)*(c.x-b.x) + (b.y-a.y)*(c.y-b.y);
    const double cos25 = 0.9063077870366499;
    return dot <= cos25 * std::sqrt(double(Distance2(a,b)) * Distance2(b,c));
}

void ReduceStroke(const std::vector<Move> &moves, size_t first, size_t end,
                  int tolerance, std::vector<bool> &keep)
{
    if (end - first < 3) return;
    std::vector<size_t> ids;
    for (size_t i = first; i < end; ++i)
        if (ids.empty() || !Same(moves[ids.back()].p, moves[i].p)) ids.push_back(i);
    if (ids.size() < 2) return; // A dot can be intentional.
    ids.back() = end - 1;
    const auto point = [&](size_t i) { return moves[ids[i]].p; };
    const size_t last = ids.size() - 1;
    const bool closed = Same(point(0), point(last));
    std::vector<bool> anchor(ids.size(), false);
    anchor[0] = anchor[last] = true;
    for (size_t i = 1; i < last; ++i)
        anchor[i] = Corner(point(i-1), point(i), point(i+1));
    if (closed) {
        // Preserve the extents even for tiny, smoothly sampled loops.
        size_t left = 0, right = 0, top = 0, bottom = 0;
        for (size_t i = 1; i < last; ++i) {
            if (point(i).x < point(left).x) left = i;
            if (point(i).x > point(right).x) right = i;
            if (point(i).y > point(top).y) top = i;
            if (point(i).y < point(bottom).y) bottom = i;
        }
        anchor[left] = anchor[right] = anchor[top] = anchor[bottom] = true;
    }
    std::vector<std::pair<size_t,size_t>> pending;
    size_t start = 0;
    for (size_t i = 1; i <= last; ++i) {
        if (!anchor[i]) continue;
        if (i > start + 1) pending.emplace_back(start, i);
        start = i;
    }
    size_t budget = 64 * ids.size(); // Leave pathological strokes untouched.
    while (!pending.empty()) {
        size_t lo = pending.back().first, hi = pending.back().second;
        pending.pop_back();
        Point a = point(lo), b = point(hi);
        long long dx = b.x-a.x, dy = b.y-a.y, len2 = Distance2(a,b);
        long long previous = 0, maxCross = 0;
        size_t split = 0;
        bool monotonic = true;
        for (size_t i = lo+1; i < hi; ++i) {
            if (budget == 0) return;
            --budget;
            long long x = point(i).x-a.x, y = point(i).y-a.y;
            long long projection = x*dx + y*dy;
            if (!len2 || projection < previous || projection > len2) {
                monotonic = false;
                split = i;
                break;
            }
            previous = projection;
            long long cross = std::llabs(x*dy - y*dx);
            if (cross > maxCross) { maxCross = cross; split = i; }
        }
        if (monotonic && maxCross <= tolerance * std::sqrt(double(len2))) continue;
        anchor[split] = true;
        if (split > lo+1) pending.emplace_back(lo, split);
        if (hi > split+1) pending.emplace_back(split, hi);
    }
    if (closed) {
        // Reject a collapsed loop or a change of winding. Use the seam as
        // origin so large page coordinates do not dominate small contours.
        if (std::count(anchor.begin(), anchor.end(), true) < 4) return;
        const auto area = [&](Point a, Point b) {
            Point origin = point(0);
            return (a.x-origin.x)*(b.y-origin.y) - (a.y-origin.y)*(b.x-origin.x);
        };
        double before = 0, after = 0;
        size_t prev = 0;
        for (size_t i = 1; i <= last; ++i) {
            before += area(point(i-1), point(i));
            if (anchor[i]) {
                after += area(point(prev), point(i));
                prev = i;
            }
        }
        if (tolerance && before * after <= 0) return;
    }
    for (size_t i = first+1; i < end-1; ++i) keep[i] = false;
    for (size_t i = 1; i < last; ++i)
        if (anchor[i]) keep[ids[i]] = true;
}
}

bool CorelReduceNodes(const std::string &input, std::string &output, int tolerance, NodeStats &stats)
{
    stats = NodeStats();
    output = input;
    std::string header, trailer;
    std::vector<Block> blocks;
    if (tolerance < 0 || tolerance > 8 || !ParseBlocks(input, header, trailer, blocks))
        return false;
    // Copy untouched byte ranges, including settings, marks and pen changes.
    size_t cursor = 0;
    std::string result;
    for (const auto &block : blocks) {
        if (block.fixed) continue;
        const auto &moves = block.moves;
        std::vector<bool> keep(moves.size(), true);
        for (size_t first = 0; first < moves.size();) {
            size_t end = first+1;
            while (end < moves.size() && moves[end].down) ++end;
            stats.before += end-first-1;
            ReduceStroke(moves, first, end, tolerance, keep);
            first = end;
        }
        for (size_t i = 0; i < moves.size(); ++i) {
            if (keep[i]) continue;
            result.append(input, cursor, moves[i].begin-cursor);
            cursor = moves[i].end;
            ++stats.removed;
        }
    }
    if (!stats.removed) return false;
    result.append(input, cursor, std::string::npos);
    output.swap(result);
    return true;
}

bool CorelOrderCuts(const std::string &input, std::string &output)
{
    output = input;
    std::string header, trailer;
    std::vector<Block> blocks;
    if (!ParseBlocks(input, header, trailer, blocks)) return false;

    // Corel exports a combined or grouped object as one block with several
    // pen-up subpaths. Cut each subpath as its own object on the same pen.
    std::vector<Block> units;
    units.reserve(blocks.size());
    for (Block &b : blocks) {
        if (b.fixed) { units.push_back(std::move(b)); continue; }
        for (Move &m : b.moves) {
            if (!m.down) {
                units.push_back(Block());
                units.back().head = b.head;
                units.back().pen = b.pen;
            }
            units.back().moves.push_back(std::move(m));
        }
    }
    blocks.swap(units);
    // Nesting is still quadratic when many large outlines overlap; leave
    // very large jobs in export order.
    if (blocks.size() > 20000) return false;
    for (Block &b : blocks) Measure(b);

    // Between fixed blocks, objects are reordered only among objects on the
    // same pen, and pens keep the order in which that stretch first used them.
    std::vector<std::vector<size_t> > groups;
    size_t stretch = 0; // first group after the latest fixed block
    for (size_t i = 0; i < blocks.size(); ++i) {
        if (blocks[i].fixed) {
            groups.push_back(std::vector<size_t>(1, i));
            stretch = groups.size();
            continue;
        }
        size_t g = stretch;
        while (g < groups.size() && blocks[groups[g][0]].pen != blocks[i].pen) ++g;
        if (g == groups.size()) groups.push_back(std::vector<size_t>());
        groups[g].push_back(i);
    }
    // The first row starts at the artwork's bottom-left. Fixed blocks do not
    // move the knife for ordering: the engine filters pen 3, and the zigzag
    // starts left to right after the bridge's guides.
    bool any = false;
    Point pos = {0, 0};
    for (const Block &b : blocks) {
        if (b.fixed) continue;
        if (!any) { pos.x = b.minX; pos.y = b.minY; any = true; }
        pos.x = std::min(pos.x, b.minX);
        pos.y = std::min(pos.y, b.minY);
    }
    if (!any) return false;
    std::vector<Placement> order;
    for (const auto &group : groups) {
        if (blocks[group[0]].fixed) {
            order.push_back({group[0], false, 0});
            continue; // emitted from its original bytes
        }
        Orderer orderer(blocks, group);
        if (!orderer.Ok()) return false;
        orderer.Run(pos, order);
    }

    std::string result;
    result.reserve(input.size() + input.size() / 4);
    result = header;
    for (const Placement &p : order) {
        const Block &b = blocks[p.block];
        if (b.fixed) result.append(input, b.rawBegin, b.rawEnd - b.rawBegin);
        else Render(b, p, result);
    }
    result += trailer;
    if (result == input) return false;
    output = result;
    return true;
}
