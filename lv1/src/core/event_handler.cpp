#include "cellos_core.h"

class EventHandler {
public:
    virtual ~EventHandler() { }
    virtual void on_code0();
    virtual void on_code1();
    virtual void on_code2();
    virtual void on_code3();
    virtual void on_code4();
    virtual void on_code5();
    virtual void on_code7();
    virtual void on_code8();
    virtual void on_code9();
    virtual void on_code12();
    virtual void on_code13();
    virtual void on_code11();
    virtual void on_kind2(u64 a, int kind, u64 b, u32 *ev);
    virtual void on_kind3(u64 a, u32 b, u32 *ev);
    virtual void on_kind4(u64 a, u64 b, u32 c, u64 d);

    int dispatch(u64 a, int kind, u64 b, u32 *ev);
};

int EventHandler::dispatch(u64 a, int kind, u64 b, u32 *ev)
{
    switch (kind) {
    case 1:
        switch (*ev) {
        case 0: on_code0(); return 1;
        case 1: on_code1(); return 1;
        case 2: on_code2(); return 1;
        case 3: on_code3(); return 1;
        case 4: on_code4(); return 1;
        case 5: on_code5(); return 1;
        case 7: on_code7(); return 1;
        case 8: on_code8(); return 1;
        case 9: on_code9(); return 1;
        case 11: on_code11(); return 1;
        case 12: on_code12(); return 1;
        case 13: on_code13(); return 1;
        }
        return 0;
    case 2:
        on_kind2(a, kind, b, ev);
        return 1;
    case 3:
        on_kind3(a, (u32)b, ev);
        return 1;
    case 4:
        on_kind4(a, *(u64 *)(ev + 2), (u32)b, *(u64 *)ev);
        return 1;
    }
    return 0;
}

void EventHandler::on_code0() { }
void EventHandler::on_code1() { }
void EventHandler::on_code2() { }
void EventHandler::on_code3() { }
void EventHandler::on_code4() { }
void EventHandler::on_code5() { }
void EventHandler::on_code7() { }
void EventHandler::on_code8() { }
void EventHandler::on_code9() { }
void EventHandler::on_code12() { }
void EventHandler::on_code13() { }
void EventHandler::on_code11() { }
void EventHandler::on_kind2(u64, int, u64, u32 *) { }
void EventHandler::on_kind3(u64, u32, u32 *) { }
void EventHandler::on_kind4(u64, u64, u32, u64) { }
