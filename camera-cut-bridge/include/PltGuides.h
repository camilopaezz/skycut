#pragma once
#include <string>
#include <vector>

// Accepts supported final cutter PLT and Corel HPGL exports.
// Returns true only when one supported enclosing frame was converted.
// Otherwise output is an exact copy of input.
bool PltConvertGuides(const std::string &input, std::string &output);

// Corel absolute, semicolon-delimited HPGL export.
bool CorelConvertGuides(const std::string &input, std::string &output);

struct GuidePoint { int x, y; };
// The five guide strokes CorelConvertGuides emits for a frame, in order:
// the direction mark, then four L corners. Each stroke is one pen-up point
// followed by pen-down points.
std::vector<std::vector<GuidePoint> > CorelGuideStrokes(int left, int bottom, int right, int top);
