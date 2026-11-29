#include <stdio.h>
void early(void) { printf("startup 70\n"); }
void normal(void) { printf("startup 100\n"); }
void bye(void) { printf("exit fn\n"); }
#pragma startup normal
#pragma startup early 70
#pragma exit bye
int main(void) { printf("main\n"); return 0; }
