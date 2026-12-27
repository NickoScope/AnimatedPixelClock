// The agent's one guide over a new firmware: src/agent/guide_merge.h. run_tests.sh builds and runs it.
#include "../../../src/agent/guide_merge.h"
#include <cstdio>
static int bad = 0, n = 0;
static void eq(const std::string &a, const std::string &b, const char *what) {
  n++;
  if (a == b) return;
  bad++;
  printf("WRONG %s\n--- got\n%s--- want\n%s", what, a.c_str(), b.c_str());
}
int main() {
  const std::string v1 = "# G\n\n## Radio\n- http only\n- six faces\n\n## Card\n- music\n- copy at four\n";
  const std::string v2 = "# G\n\n## Radio\n- http only\n- seven faces\n- louder\n\n## Voice\n- say\n- hear\n\n## Card\n- music\n- copy at four\n- journal\n";
  const auto w = guide_sums(v1);
  eq(guide_merge("", v1, {}), v1, "the first time: the firmware's");
  eq(guide_merge(v1, v1, w), v1, "the same firmware: nothing changes");
  eq(guide_merge(v1, v2, w), v2, "untouched by the owner: the new one, whole");
  eq(guide_merge("# G\n\n## Radio\n- http only\n- not above 25 in the morning\n- six faces\n\n## Card\n- music\n- copy at four\n", v2, w),
     "# G\n\n## Radio\n- http only\n- seven faces\n- louder\n- not above 25 in the morning\n\n## Voice\n- say\n- hear\n\n## Card\n- music\n- copy at four\n- journal\n", "the owner's line stays");
  eq(guide_merge("# G\n\n## Radio\n- http only\n- six faces\n\n## Card\n- music\n", v2, w),
     "# G\n\n## Radio\n- http only\n- seven faces\n- louder\n\n## Voice\n- say\n- hear\n\n## Card\n- music\n- journal\n", "what the owner removed does not come back");
  eq(guide_merge("# G\n\n## Radio\n- http only\n- six faces, I like Deck\n\n## Card\n- music\n- copy at four\n\n## My lamp\n- is called Beacon\n", v2, w),
     "# G\n\n## Radio\n- http only\n- seven faces\n- louder\n- six faces, I like Deck\n\n## Voice\n- say\n- hear\n\n## Card\n- music\n- copy at four\n- journal\n\n## My lamp\n- is called Beacon\n", "a changed line and an own chapter stay");
  eq(guide_merge("my own words only\n", v2, w), "my own words only\n- seven faces\n- louder\n\n## Voice\n- say\n- hear\n- journal\n", "all rewritten: the new things are not lost") ;
  const std::string once = guide_merge("# G\n\n## Radio\n- http only\n- mine\n\n## Card\n- music\n", v2, w);
  eq(guide_merge(once, v2, guide_sums(v2)), once, "a second start of the same firmware changes nothing");
  eq(guide_merge("# G\r\n\r\n## Radio\r\n- http only  \r\n- six faces\r\n\r\n## Card\r\n- music\r\n- copy at four\r\n", v2, w), v2, "a browser's line ends do not count");
  printf("guide_merge: %d checks, %d wrong\n", n, bad);
  return bad != 0;
}
