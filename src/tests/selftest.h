#pragma once
namespace tag {
// Runs the deterministic movement test suite against the Phase-2 test course.
// Returns the number of failed checks.
int runSelfTests(const char* reportPath);
}
