#include "t_hard2.h"
int shared_counter = 12;
char shared_name[] = "module2";
static int hidden(int v) { return v + 1000; }
int shared_add(int a, int b) { return hidden(a + b) - 1000; }
int shared_get(void) { return shared_counter; }
int shared_triple(int v) { return v * 3; }
