#include "CutOrder.h"
#include "PltGuides.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <regex>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
int failures = 0;
void Check(bool ok, const char *what) {
    if (!ok) { std::cerr << "FAILED: " << what << "\n"; ++failures; }
}
std::string Read(const std::string &path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open fixture: " + path);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
const char *kHead = "IN;VS32,5;WU0;PW0.350,5;";
std::string Object(const std::string &moves, int pen = 5) {
    return "LT;SP" + std::to_string(pen) + ";" + moves;
}
std::string Line(int x1, int y1, int x2, int y2, int pen = 5) {
    return Object("PU" + std::to_string(x1) + " " + std::to_string(y1) + ";PD" +
                  std::to_string(x2) + " " + std::to_string(y2) + ";", pen);
}
std::string Square(int x, int y, int s, int pen = 5) {
    auto p = [](int a, int b) { return std::to_string(a) + " " + std::to_string(b) + ";"; };
    return Object("PU" + p(x, y) + "PD" + p(x + s, y) + "PD" + p(x + s, y + s) +
                  "PD" + p(x, y + s) + "PD" + p(x, y), pen);
}
std::string Job(const std::vector<std::string> &objects) {
    std::string s = kHead;
    for (const auto &o : objects) s += o;
    return s + "SP0;";
}
// Undirected drawn segments, so reordering and reversing can be compared
// against the original cut geometry.
std::vector<std::string> Segments(const std::string &job) {
    std::regex move("P([UD])(-?[0-9]+)[ ,](-?[0-9]+);");
    std::vector<std::string> out;
    std::string last;
    for (std::sregex_iterator it(job.begin(), job.end(), move), end; it != end; ++it) {
        std::string point = (*it)[2].str() + "," + (*it)[3].str();
        if ((*it)[1] == "D") out.push_back(std::min(last, point) + "|" + std::max(last, point));
        last = point;
    }
    std::sort(out.begin(), out.end());
    return out;
}
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    std::string out;

    // Horizontal parallel lines, all exported left to right and top first:
    // rows go bottom to top and alternate direction instead of returning.
    std::string parallel = Job({Line(0, 200, 1000, 200), Line(0, 100, 1000, 100), Line(0, 0, 1000, 0)});
    Check(CorelOrderCuts(parallel, out), "parallel lines reordered");
    Check(out == Job({Line(0, 0, 1000, 0), Line(1000, 100, 0, 100), Line(0, 200, 1000, 200)}),
          "parallel lines zigzag bottom to top");
    Check(!CorelOrderCuts(out, out) , "ordered output is stable");

    // Grid of squares exported in reverse: bottom row left to right, next
    // row right to left. The vendor enters a closed shape at the midpoint of
    // its first segment, so each square starts on the edge whose midpoint is
    // nearest the knife, keeping its winding.
    std::string grid = Job({Square(400, 400, 100), Square(200, 400, 100), Square(0, 400, 100),
                            Square(400, 0, 100), Square(200, 0, 100), Square(0, 0, 100)});
    Check(CorelOrderCuts(grid, out), "grid reordered");
    Check(out == std::string(kHead) +
          "LT;SP5;PU0 0;PD100 0;PD100 100;PD0 100;PD0 0;"
          "LT;SP5;PU200 100;PD200 0;PD300 0;PD300 100;PD200 100;"
          "LT;SP5;PU400 100;PD400 0;PD500 0;PD500 100;PD400 100;"
          "LT;SP5;PU400 400;PD500 400;PD500 500;PD400 500;PD400 400;"
          "LT;SP5;PU300 400;PD300 500;PD200 500;PD200 400;PD300 400;"
          "LT;SP5;PU100 400;PD100 500;PD0 500;PD0 400;PD100 400;SP0;",
          "grid zigzags and closed shapes keep their winding");
    Check(Segments(out) == Segments(grid), "grid geometry preserved");

    // Shapes nested inside a closed shape are cut before the enclosing shape.
    std::string nested = Job({Square(0, 0, 1000), Square(400, 400, 100)});
    Check(CorelOrderCuts(nested, out), "nested reordered");
    Check(out.find("PU400 400;") < out.find("PU0 0;"), "inner shape before outer shape");

    // Two tall outlines side by side, each holding a column of letters. Rows
    // are one letter tall and sweep across both outlines, instead of
    // finishing one whole column first. Each outline is cut right after its
    // last letter.
    std::vector<std::string> columns = {Square(0, 0, 1000), Square(2000, 0, 1000)};
    for (int y = 100; y < 1000; y += 300) {
        columns.push_back(Square(100, y, 200));
        columns.push_back(Square(2100, y, 200));
    }
    std::string tall = Job(columns);
    Check(CorelOrderCuts(tall, out), "tall outlines reordered");
    std::vector<size_t> at;
    for (const char *start : {"PU100 100;", "PU2100 300;", "PU2100 400;", "PU300 400;", "PU100 700;"})
        at.push_back(out.find(start));
    Check(std::is_sorted(at.begin(), at.end()) && at.back() != std::string::npos,
          "rows sweep across both outlines, alternating");
    size_t lastLeft = out.find("PD300 900;"), lastRight = out.find("PD2300 900;");
    size_t outerLeft = out.find("PD1000 0;"), outerRight = out.find("PD3000 0;");
    Check(outerLeft != std::string::npos && outerRight != std::string::npos &&
          outerLeft > lastLeft && outerRight > lastRight, "outline after its last letter");
    Check(Segments(out) == Segments(tall), "tall outline geometry preserved");

    // Pen 3 holds manual registration marks: one combined block is kept
    // whole, byte for byte, in its export position. The marks do not move
    // the knife for ordering, so the zigzag still starts bottom-left.
    std::string marks = Object("PU5000 5000;PD5100 5000;PU0 5000;PD100 5000 ;", 3);
    std::string manual = Job({marks, Line(0, 100, 10, 100), Line(0, 0, 10, 0)});
    Check(CorelOrderCuts(manual, out), "manual-mark job reordered");
    Check(out == Job({marks, Line(0, 0, 10, 0), Line(10, 100, 0, 100)}),
          "pen-3 marks kept whole and first");
    // Objects are never reordered across a mark (pens 5, 3, 5); a stroke may
    // still be reversed in place.
    std::string between = Job({Line(0, 100, 10, 100), Object("PU0 50;PD5 50;", 3), Line(0, 0, 10, 0)});
    Check(CorelOrderCuts(between, out) &&
          out == Job({Line(0, 100, 10, 100), Object("PU0 50;PD5 50;", 3), Line(10, 0, 0, 0)}),
          "no reordering across a pen-3 mark");
    // Rows span one full shape height: centres 75 apart with height 100
    // share a row and one sweep direction.
    std::string close = Job({Square(0, 0, 100), Square(300, 75, 100), Square(600, 0, 100)});
    Check(CorelOrderCuts(close, out) || out == close, "close rows ordered");
    Check(out.find("PU0 0;") < out.find("300 75;") && out.find("300 75;") < out.find("600 0;"),
          "shapes within one shape height form one row");

    // A combined object (one block, several subpaths) is split and ordered.
    std::string combined = Job({Object("PU0 100;PD10 100;PU0 0;PD10 0;")});
    Check(CorelOrderCuts(combined, out), "combined object reordered");
    Check(out == Job({Line(0, 0, 10, 0), Line(10, 100, 0, 100)}), "combined subpaths zigzag");
    Check(Segments(out) == Segments(combined), "combined geometry preserved");

    // Pens keep the export's first-use order; reordering stays within a pen.
    std::string pens = Job({Line(0, 100, 10, 100, 4), Line(0, 0, 10, 0, 5), Line(0, 0, 10, 0, 4)});
    Check(CorelOrderCuts(pens, out), "pens reordered");
    Check(out == Job({Line(0, 0, 10, 0, 4), Line(10, 100, 0, 100, 4), Line(0, 0, 10, 0, 5)}),
          "pen groups keep their order");

    // Unsupported or already ordered jobs are copied exactly.
    std::string relative = parallel;
    relative.insert(relative.find("LT;"), "PR;");
    Check(!CorelOrderCuts(relative, out) && out == relative, "relative moves unchanged");
    std::vector<std::string> deep;
    for (int i = 0; i < 300; ++i) deep.push_back(Square(-i, -i, 2 * i + 1));
    std::string concentric = Job(deep);
    Check(!CorelOrderCuts(concentric, out) && out == concentric, "deep nesting left in export order");
    std::string single = Job({Line(0, 0, 10, 0)});
    Check(!CorelOrderCuts(single, out) && out == single, "single object unchanged");
    std::string plt = Read(std::string(argv[1]) + "/corteLa.plt");
    Check(!CorelOrderCuts(plt, out) && out == plt, "final cutter dialect unchanged");

    // Real Corel export after guide conversion: the guide block stays first
    // and unchanged, the vertical lines zigzag left to right from the bottom,
    // and the enclosing outline is cut last.
    std::string job = Read(std::string(argv[1]) + "/skycutexport.job"), guided;
    Check(PltConvertGuides(job, guided), "fixture guides converted");
    Check(CorelOrderCuts(guided, out), "fixture reordered");
    size_t art = guided.find("LT;\r\nSP5;");
    Check(out.substr(0, art) == guided.substr(0, art), "guide block preserved");
    Check(Segments(out) == Segments(guided), "fixture geometry preserved");
    Check(out.find("SP5;\r\nPU-18002 -2003;\r\nPD-18002 1997;\r\nLT;\r\nSP5;\r\nPU-16002 1997;\r\n"
                   "PD-16002 -2003;") == art + 5, "fixture lines start bottom-left and alternate");
    Check(out.find("PU17998 -2003;\r\nPD17998 1997;") != std::string::npos, "last line alternates");
    Check(out.rfind("LT;\r\nSP5;") > out.find("PD17998"), "enclosing outline cut last");
    Check(out.substr(out.size() - 4) == "SP0;", "trailer preserved");
    Check(!CorelOrderCuts(out, guided), "fixture ordering is stable");
    // Unguided export orders the same way without CutOutline.
    Check(CorelOrderCuts(job, out) && out.substr(0, job.find("LT;\r\nSP1;")) ==
          job.substr(0, job.find("LT;\r\nSP1;")), "unguided export reordered");
    // Corel can export the frame after artwork; guide conversion then puts
    // the guides there. They stay whole and in place.
    size_t frame = job.find("LT;\r\nSP1;"), firstArt = job.find("LT;\r\nSP5;");
    std::string late = job.substr(0, frame) + job.substr(firstArt, job.size() - 4 - firstArt) +
                       job.substr(frame, firstArt - frame) + "SP0;";
    Check(PltConvertGuides(late, guided), "late frame guides converted");
    size_t g0 = guided.find("SP8;"), g1 = guided.find("SP0;");
    std::string block = guided.substr(guided.rfind("LT;", g0), g1 - guided.rfind("LT;", g0));
    Check(CorelOrderCuts(guided, out), "late frame job reordered");
    Check(out.find(block) != std::string::npos, "late guide block kept whole");
    Check(Segments(out) == Segments(guided), "late frame geometry preserved");
    // Pen-8 artwork shaped like guides (a 120-unit stroke, then four 400-unit
    // axis strokes) must not be mistaken for them and hide the real guides.
    std::string decoy = Line(-900, -600, -900, -480, 8);
    for (int x : {-800, -700, -600, -500})
        decoy += Object("PU" + std::to_string(x) + " -900;PD" + std::to_string(x) + " -500;PD" +
                        std::to_string(x) + " -100;", 8);
    std::string decoyed = late;
    decoyed.insert(decoyed.find("LT;\r\nSP5;"), decoy);
    Check(PltConvertGuides(decoyed, guided), "decoy job guides converted");
    Check(CorelOrderCuts(guided, out), "decoy job reordered");
    Check(out.find(block) != std::string::npos, "guides kept whole after pen-8 decoy");
    Check(Segments(out) == Segments(guided), "decoy job geometry preserved");
    // A frame taller than wide uses the rotated guide layout.
    std::string rotated = std::regex_replace(job, std::regex("P([UD])(-?[0-9]+) (-?[0-9]+);"), "P$1$3 $2;");
    Check(PltConvertGuides(rotated, guided), "tall frame guides converted");
    g0 = guided.find("SP8;");
    size_t a0 = guided.find("LT;\r\nSP5;");
    std::string tallBlock = guided.substr(guided.rfind("LT;", g0), a0 - guided.rfind("LT;", g0));
    Check(CorelOrderCuts(guided, out), "tall frame job reordered");
    Check(out.substr(0, a0) == guided.substr(0, a0), "tall frame guides kept first");
    Check(out.find(tallBlock) != std::string::npos, "tall frame guides kept whole");

    NodeStats stats;
    const std::string line = "PU0 0;PD20 0;";
    const std::string dense = "PU0 0;PD0 0;PD5 0;PD5 0;PD20 0;";
    const std::string bend = "PU0 0;PD10 2;PD20 0;";
    const std::string mark = Object(dense, 3);
    const std::string sample = Job({mark, Object(dense + bend)});
    Check(CorelReduceNodes(sample, out, 0, stats) && out == Job({mark, Object(line + bend)}) &&
          stats.before == 6 && stats.removed == 3, "exact, duplicate, pen-up and mark preservation");
    Check(CorelReduceNodes(sample, out, 1, stats) && out == Job({mark, Object(line + bend)}),
          "below tolerance keeps bend");
    Check(CorelReduceNodes(sample, out, 2, stats) && out == Job({mark, Object(line + line)}),
          "at tolerance simplifies bend");
    const std::string closed = Job({Object(dense + "PD20 20;PD0 20;PD0 0;")});
    Check(CorelReduceNodes(closed, out, 8, stats) &&
          out == Job({Object(line + "PD20 20;PD0 20;PD0 0;")}), "closed contour keeps corners and seam");
    for (const auto &unchanged : std::vector<std::string>{
            plt, sample + "PR;", Job({Object("PU0 0;PD10 3;PD20 0;")}),
            Job({Object("PU0 0;PD10 0;PD3 0;")}), Job({Object("PU1 1;PD1 1;PD1 1;")}),
            Job({Square(0, 0, 1)}), Job({Object("PU0 0;PD100 20;PD200 0;")})})
        Check(!CorelReduceNodes(unchanged, out, 8, stats) && out == unchanged, "protected or unsupported");
    std::string large = "PU0 0;";
    for (int i=1; i<=50000; ++i) large += "PD" + std::to_string(i) + " 0;";
    Check(CorelReduceNodes(Job({Object(large)}), out, 0, stats) &&
          out == Job({Line(0,0,50000,0)}) && stats.removed == 49999, "large straight stroke");
    if (failures) return 1;
    std::cout << "Cut order: zigzag rows, parallel lines, grid, nesting, pens, guides, "
                 "tall outlines, manual marks, geometry, stability and unsupported inputs passed.\n";
}
