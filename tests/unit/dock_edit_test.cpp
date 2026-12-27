#include "DockEdit.h"
#include "DockLayout.h"

#include <cstdio>

namespace {
int failures = 0;

void check(bool ok, const char *what, int line)
{
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    }
}
#define CHECK(cond) check((cond), #cond, __LINE__)

void verifyMoves(const QStringList &order)
{
    // 对每一格穷举前后缝。凡能落下，重启后顺序不变，选中格仍指向被拖动的项。
    for (int source = 0; source < order.size(); ++source) {
        const DockEdit::Item item{ order.at(source), source };
        for (int before = 0; before < order.size(); ++before) {
            const auto result = DockEdit::place(order, item, before);
            if (source == before || source + 1 == before || source == order.size() - 1)
                CHECK(!result);
            if (!result)
                continue;
            const auto &next = result->order;
            CHECK(next != order);
            CHECK(next.value(result->selected) == item.key);
            CHECK(next == DockLayout::sanitize(DockLayout::serialize(next)));
            CHECK(next.count("pager") == 1 && next.last() == "lock");
            CHECK(DockLayout::hasAnyAction(next));
            if (item.key == "sep")
                CHECK(next.count("sep") == order.count("sep"));
        }
    }
}
} // namespace

int main()
{
    using namespace DockEdit;
    const QStringList base{ "open", "sep", "list", "copy", "sep", "info", "pager", "lock" };
    const QStringList minimal{ "pager", "open", "lock" };
    verifyMoves(base);
    verifyMoves(minimal);
    verifyMoves(DockLayout::defaultOrder());

    // 旧位置上的邻居不会成为下一次「移出」的对象。
    const auto moved = place(base, { "open", 0 }, 6);
    CHECK(moved && moved->selected == 4 && moved->order.at(4) == "open");
    if (moved) {
        const auto back = remove(moved->order, { "open", moved->selected });
        CHECK(back && !back->order.contains("open") && back->order.contains("list")
              && back->selected == -1);
    }
    const auto sep = place(base, { "sep", 1 }, 6);
    CHECK(sep && sep->selected == 5 && sep->order.indexOf("sep") != sep->selected);
    CHECK(!place(base, { "sep", 1 }, 0));
    CHECK(!place(base, { "sep", 1 }, 7));
    CHECK(!place(base, { "sep", 1 }, 4));
    CHECK(!place(base, { "sep" }, 1));
    CHECK(!place(base, { "copy", 0 }, 4));
    CHECK(!place(base, { "copy", -2 }, 4));
    CHECK(!place(base, { "copy", 90 }, 4));
    CHECK(!place(base, { "lock", 7 }, 0));
    CHECK(!place(base, { "unknown" }, 0));
    CHECK(!place(base, { "print" }, -1));
    CHECK(!place(base, { "print" }, base.size()));
    CHECK(!remove(base, { "sep", 2 }));
    CHECK(!remove(base, { "pager", 6 }));
    CHECK(!remove(base, { "lock", 7 }));
    CHECK(!remove(minimal, { "open", 1 }));
    CHECK(!canRemove(minimal, 1));
    CHECK(canRemove(base, 1));
    CHECK(!add(base, "copy"));
    CHECK(!add(base, "pager"));
    CHECK(!add(base, "lock"));
    CHECK(!add(base, " OPEN "));
    CHECK(!add({ "open", "sep", "pager", "lock" }, "sep"));

    const auto print = add(base, "print");
    CHECK(print && print->selected == 6 && print->order.at(7) == "pager");
    const auto info = add(minimal, "info");
    CHECK(info && info->selected == 2 && info->order.at(3) == "lock");
    const auto split = add(base, "sep");
    CHECK(split && split->selected == 6 && split->order.count("sep") == 3);
    return failures ? 1 : 0;
}
