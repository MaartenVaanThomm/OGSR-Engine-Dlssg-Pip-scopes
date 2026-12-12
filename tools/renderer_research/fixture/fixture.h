#pragma once
#include <iosfwd>
#include <string>
#include <vector>

namespace renderer_fixture {
// Tokens and records remain ordered and are independent of graphics API handles.
struct Record { std::string kind; std::vector<std::string> fields; };
struct Fixture { std::vector<Record> records; };
Fixture read(std::istream& input);
void validate(const Fixture& fixture);
void write(std::ostream& output, const Fixture& fixture);
}
