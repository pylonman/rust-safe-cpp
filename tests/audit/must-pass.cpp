// Nothing in this file may be flagged by scripts/audit.awk. Not compiled.
Foo(const Foo&) = delete;
Foo& operator=(const Foo&) = delete("no copies");
Foo(Foo&&) = delete ("moves too");
void f1() { pool.free(handle); }
void f2() { arena->free(handle); }
void f3() { log.printf(line); }
int newValue = 0; int renew(int); bool deleted = false; int throws = 0;
auto t = std::make_unique<Foo>();
/* don't delete this */ int ok = 1;
/* a block comment with new Foo
   and delete p over
   several lines */ int also_ok = 2;
constexpr auto text = "new Foo; delete p; throw";
constexpr auto glob = "src/*.cpp";
int fine = 3;  // new Foo in a comment
void f4() { delete p; }  // SAFETY: audited exemption
