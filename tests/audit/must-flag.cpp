// Every line below the header must be flagged by scripts/audit.awk. Not compiled.
auto a = new Foo;
auto b = ::new Foo;
auto c = new(std::nothrow) Foo;
auto d = new (buf) Foo;
auto e = new int[4];
void f1() { delete p; }
void f2() { delete(p); }
void f3() { ::delete p; }
void f4() { delete[] p; }
void f5() { throw(Err{}); }
void f6() { throw Err{}; }
void f7() { throw; }
void f8() { std::free(p); }
void f9() { p = malloc(8); }
void g1() { q = reinterpret_cast<char*>(p); }
void g2() { std::printf("hi"); }
char q = '"'; void g3() { delete p; }
/* a */ x(); /* b */ delete p;
constexpr auto glob = "src/*.cpp"; void g4() { delete p; }
void g5() { delete p; } /* a comment that runs on
to here */ void g6() { delete p; } /* another */
