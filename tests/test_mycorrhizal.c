#include "mycorrhizal-relay.h"
#include <stdio.h>
int main(void) {
    printf("=== Mycorrhizal Relay Tests ===\n");
    int f = myco_test();
    if (f == 0) printf("ALL PASSED\n");
    else printf("%d FAILURES\n", f);
    return f;
}
