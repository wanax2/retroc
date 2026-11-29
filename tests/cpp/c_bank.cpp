// A typical early-90s C++ program: class hierarchy, string class, container, streams
#include <iostream.h>
#include <iomanip.h>
#include <string.h>
#include <stdlib.h>

class String {
    char *p;
public:
    String(const char *s = "") { p = new char[strlen(s) + 1]; strcpy(p, s); }
    String(const String &s) { p = new char[strlen(s.p) + 1]; strcpy(p, s.p); }
    ~String() { delete[] p; }
    String &operator=(const String &s) { if (&s != this) { delete[] p; p = new char[strlen(s.p) + 1]; strcpy(p, s.p); } return *this; }
    friend String operator+(const String &a, const String &b) {
        char *t = new char[strlen(a.p) + strlen(b.p) + 1];
        strcpy(t, a.p); strcat(t, b.p);
        String r(t);
        delete[] t;
        return r;
    }
    int operator==(const String &s) const { return strcmp(p, s.p) == 0; }
    int operator<(const String &s) const { return strcmp(p, s.p) < 0; }
    int length() const { return strlen(p); }
    operator const char *() const { return p; }
    friend ostream &operator<<(ostream &os, const String &s) { return os << s.p; }
};

class Account {
protected:
    String owner;
    long cents;
    static int nextId;
    int id;
public:
    Account(const String &who, long c) : owner(who), cents(c), id(nextId++) {}
    virtual ~Account() {}
    virtual void endOfMonth() {}
    virtual const char *kind() const = 0;
    void deposit(long c) { cents += c; }
    virtual int withdraw(long c) { if (c > cents) return 0; cents -= c; return 1; }
    long balance() const { return cents; }
    const String &name() const { return owner; }
    friend ostream &operator<<(ostream &os, const Account &a);
};
int Account::nextId = 1000;

ostream &operator<<(ostream &os, const Account &a)
{
    os << setw(5) << a.id << ' ' << setw(8) << a.kind() << ' ';
    os.setf(ios::left, ios::adjustfield);
    os << setw(10) << a.owner;
    os.setf(ios::right, ios::adjustfield);
    os << setw(8) << a.cents / 100 << '.' << setfill('0') << setw(2) << a.cents % 100 << setfill(' ');
    return os;
}

class Checking : public Account {
    long fee;
public:
    Checking(const String &who, long c, long f = 150) : Account(who, c), fee(f) {}
    const char *kind() const { return "checking"; }
    void endOfMonth() { cents -= fee; }
};

class Savings : public Account {
    int ratePermille;
public:
    Savings(const String &who, long c, int r) : Account(who, c), ratePermille(r) {}
    const char *kind() const { return "savings"; }
    void endOfMonth() { cents += cents * ratePermille / 1000; }
    int withdraw(long c) { if (c > 50000) return 0; return Account::withdraw(c); }
};

template <class T>
class Vector {
    T *data;
    int n, cap;
public:
    Vector() : data(0), n(0), cap(0) {}
    ~Vector() { delete[] data; }
    void push(T v) {
        if (n == cap) {
            cap = cap ? cap * 2 : 4;
            T *nd = new T[cap];
            for (int i = 0; i < n; i++) nd[i] = data[i];
            delete[] data;
            data = nd;
        }
        data[n++] = v;
    }
    T &operator[](int i) { return data[i]; }
    int size() const { return n; }
};

int byName(const void *a, const void *b)
{
    Account *x = *(Account **)a, *y = *(Account **)b;
    return x->name() < y->name() ? -1 : y->name() < x->name() ? 1 : 0;
}

int main()
{
    Vector<Account *> bank;
    bank.push(new Checking("Smith", 125075));
    bank.push(new Savings("Jones", 990000, 4));
    bank.push(new Checking("Adams", 5000, 200));
    bank.push(new Savings("Brown", 25, 10));
    String full = String("Mc") + "Donald";
    bank.push(new Checking(full, 77777));
    cout << "Bank has " << bank.size() << " accounts" << endl;
    if (!bank[0]->withdraw(200000)) cout << "Smith: insufficient funds" << endl;
    if (!bank[1]->withdraw(60000)) cout << "Jones: limit exceeded" << endl;
    bank[2]->deposit(1234);
    for (int m = 0; m < 3; m++) for (int i = 0; i < bank.size(); i++) bank[i]->endOfMonth();
    qsort(&bank[0], bank.size(), sizeof(Account *), byName);
    long total = 0;
    for (int i = 0; i < bank.size(); i++) { cout << *bank[i] << endl; total += bank[i]->balance(); }
    cout << "Total: " << total / 100 << '.' << setfill('0') << setw(2) << total % 100 << endl;
    cout << "Longest name: ";
    int best = 0;
    for (int i = 1; i < bank.size(); i++) if (bank[i]->name().length() > bank[best]->name().length()) best = i;
    cout << bank[best]->name() << " (" << strlen(bank[best]->name()) << ")" << endl;
    for (int i = 0; i < bank.size(); i++) delete bank[i];
    return 0;
}
