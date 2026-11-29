// templates (Turbo C++ 3.0 / Borland C++ 3.x)
#include <stdio.h>
#include <string.h>

template <class T> T maxOf(T a, T b) { return a > b ? a : b; }
template <class T> void swapIt(T &a, T &b) { T t = a; a = b; b = t; }
char *maxOf(char *a, char *b) { return strcmp(a, b) > 0 ? a : b; }

template <class T, int N = 8>
class Stack {
    T items[N];
    int top;
public:
    static int instances;
    Stack() : top(0) { instances++; }
    ~Stack() { instances--; }
    void push(const T &v);
    T pop();
    int size() const { return top; }
    int capacity() const { return N; }
    int empty() const { return top == 0; }
};
template <class T, int N> int Stack<T, N>::instances = 0;
template <class T, int N> void Stack<T, N>::push(const T &v) { if (top < N) items[top++] = v; }
template <class T, int N> T Stack<T, N>::pop() { return items[--top]; }

template <class T>
class List {
    struct Node {
        T value;
        Node *next;
        Node(const T &v, Node *n) : value(v), next(n) {}
    };
    Node *head;
    int n;
public:
    List() : head(0), n(0) {}
    ~List() { while (head) { Node *t = head; head = head->next; delete t; } }
    void add(const T &v) { head = new Node(v, head); n++; }
    int count() const { return n; }
    T sum() const { T s = 0; for (Node *p = head; p; p = p->next) s += p->value; return s; }
    void print() const { printf("["); for (Node *p = head; p; p = p->next) printf(" %g", (double)p->value); printf(" ]\n"); }
};

template <class K, class V>
struct Pair {
    K key;
    V value;
    Pair() {}
    Pair(K k, V v) : key(k), value(v) {}
};

template <class T> T sumArray(T *a, int n) { T s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }

struct Money {
    long cents;
    Money(long c = 0) : cents(c) {}
    int operator>(const Money &o) const { return cents > o.cents; }
};

int main()
{
    printf("%d %g %c\n", maxOf(3, 9), maxOf(2.5, 1.5), maxOf('a', 'z'));
    char s1[] = "apple", s2[] = "banana";
    printf("%s\n", maxOf(s1, s2));
    Money m = maxOf(Money(150), Money(99));
    printf("money %ld\n", m.cents);
    int x = 1, y = 2;
    swapIt(x, y);
    double dx = 1.5, dy = -2.5;
    swapIt(dx, dy);
    printf("%d %d %g %g\n", x, y, dx, dy);

    Stack<int> si;
    Stack<double, 3> sd;
    for (int i = 0; i < 10; i++) si.push(i * i);
    sd.push(1.5); sd.push(2.5); sd.push(3.5); sd.push(4.5);
    printf("si size %d cap %d, sd size %d cap %d\n", si.size(), si.capacity(), sd.size(), sd.capacity());
    while (!si.empty()) printf("%d ", si.pop());
    printf("\n%g %g\n", sd.pop(), sd.pop());
    printf("instances %d %d\n", Stack<int>::instances, Stack<double, 3>::instances);
    {
        Stack<int, 8> again;
        printf("same type instances %d\n", Stack<int>::instances);
    }
    List<int> li;
    for (int k = 1; k <= 5; k++) li.add(k);
    li.print();
    printf("count %d sum %d\n", li.count(), li.sum());
    List<double> ld;
    ld.add(0.25); ld.add(0.5);
    printf("dsum %g\n", ld.sum());
    Pair<int, const char *> p(7, "seven");
    Pair<char, double> q('q', 9.75);
    printf("%d=%s %c=%g\n", p.key, p.value, q.key, q.value);
    int arr[] = {1, 2, 3, 4};
    double darr[] = {0.5, 0.25};
    printf("%d %g\n", sumArray(arr, 4), sumArray(darr, 2));
    Stack<Pair<int, int> > sp;
    sp.push(Pair<int, int>(1, 2));
    Pair<int, int> top = sp.pop();
    printf("pair %d %d\n", top.key, top.value);
    return 0;
}
