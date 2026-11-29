#undef assert
#ifdef NDEBUG
#define assert(p) ((void)0)
#else
#ifdef __cplusplus
extern "C" void __assertfail(char *msg, char *cond, char *file, int line);
#else
void __assertfail(char *msg, char *cond, char *file, int line);
#endif
#define assert(p) ((p) ? (void)0 : (void)__assertfail("Assertion failed: %s, file %s, line %d\n", #p, __FILE__, __LINE__))
#endif
