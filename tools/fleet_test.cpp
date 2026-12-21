// Fleet rules on a PC: the board's own matching code (airwatch_v2/airwatch_match.h)
// against tools/fleet_cases.txt. Each case says what a network name gets today
// ("now") and what it should get ("want"):
//   police = a HIGH police name: alerts, whatever else the name says
//   maybe  = a LOW name (Sheriff, Cradlepoint ...): alerts as MAYBE
//   fleet  = silenced as Fire / EMS / transit / school
//   none   = no name signature (the device can still alert on other evidence)
// It fails when "now" is not what the code does (so moving or changing the
// code can't change behaviour unnoticed), and lists every case where "want"
// differs from "now": the rule changes to decide on.
//   g++ -std=c++17 -O1 -fsanitize=address,undefined -o /tmp/fleet_test tools/fleet_test.cpp && /tmp/fleet_test
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include "../airwatch_v2/airwatch_match.h"

static std::string trim(std::string s) {
  while (!s.empty() && isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
  size_t i = 0;
  while (i < s.size() && isspace(static_cast<unsigned char>(s[i]))) ++i;
  return s.substr(i);
}

// What the board decides for a network name (as it does: upper case, the first 32 characters).
static std::string decide(const std::string& name, std::string& rule) {
  std::string up = name.substr(0, AIRWATCH_FLEET_SSID_MAX);
  for (char& c : up) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
  bool ignored = false;
  const SSIDTarget* m = classifySsid(up.c_str(), ignored);
  rule.clear();
  if (m) rule = m->pattern;
  if (ignored) {
    const int r = ignoredSsidRule(up.c_str());
    rule = r >= 0 ? ignoredSsidTargets[r].pattern : "?";
    return "fleet";
  }
  if (!m) return "none";
  return m->category == CAT_HIGH_CONF ? "police" : m->category == CAT_LOW_CONF ? "maybe" : "minor";
}

int main(int argc, char** argv) {
  const char* path = argc > 1 ? argv[1] : "tools/fleet_cases.txt";
  std::ifstream in(path);
  if (!in) { std::cerr << "cannot open " << path << "\n"; return 2; }
  std::string line;
  int n = 0, wrong = 0, proposals = 0;
  std::vector<std::string> todo;
  while (std::getline(in, line)) {
    if (trim(line).empty() || trim(line)[0] == '#') continue;
    std::vector<std::string> f;
    std::stringstream ss(line);
    std::string part;
    while (std::getline(ss, part, '|')) f.push_back(trim(part));
    if (f.size() < 3) { std::cerr << "bad line: " << line << "\n"; return 2; }
    ++n;
    std::string rule;
    const std::string got = decide(f[0], rule);
    if (got != f[1]) {
      ++wrong;
      std::cerr << "CHANGED: \"" << f[0] << "\" is now " << got << " (" << rule << "), the list says " << f[1] << "\n";
    }
    if (f[2] != f[1]) {
      ++proposals;
      todo.push_back("  \"" + f[0] + "\": " + f[1] + " -> " + f[2] + "   [" + (rule.empty() ? "-" : rule) + "]" +
                     (f.size() > 3 ? "  " + f[3] : ""));
    }
  }
  // MATCH_TOKEN_START (BLE and WPS brand names): a brand inside a longer word is not that brand.
  struct { const char* text; const char* pat; bool want; } modeCases[] = {
    {"AXON BODY 3", "AXON", true},   {"AXON3-X1234", "AXON", true}, {"AXONCAM", "AXON", true},
    {"MY-AXON", "AXON", true},       {"JAXONS-LAPTOP", "AXON", false}, {"JAXON'S BUDS", "AXON", false},
    {"MAXON", "AXON", false},        {"SAXONY", "AXON", false},     {"TASER 7", "TASER", true},
    {"TASER7", "TASER", true},       {"STASER", "TASER", false},
  };
  for (const auto& c : modeCases) {
    if (patternMatches(c.text, c.pat, MATCH_TOKEN_START) != c.want) {
      ++wrong;
      std::cerr << "TOKEN_START: \"" << c.text << "\" vs " << c.pat << " should be " << (c.want ? "a match" : "no match") << "\n";
    }
  }
  std::cout << n << " names checked against the board's code";
  if (!todo.empty()) {
    std::cout << "; " << proposals << " where today's rules and what they should do differ:\n";
    for (const auto& t : todo) std::cout << t << "\n";
  } else {
    std::cout << ", all as they should be\n";
  }
  return wrong ? 1 : 0;
}
