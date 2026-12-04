#include "test_util.h"

int main() {
    for (const auto& t : test::tests()) {
        t.second();
    }
    if (test::failures() == 0) {
        std::printf("All %zu tests passed\n", test::tests().size());
        return 0;
    }
    std::printf("%d failure(s)\n", test::failures());
    return 1;
}