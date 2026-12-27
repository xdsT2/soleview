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

QString k(const char *s)
{
    return QString::fromLatin1(s);
}

// 去掉分隔线后的相对顺序：用来验证「只加一条分隔线，不挪无关按钮」。
QStringList withoutSeparators(const QStringList &order)
{
    QStringList out;
    for (const QString &key : order) {
        if (!DockLayout::isSeparator(key))
            out << key;
    }
    return out;
}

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

void verifyPrimitives()
{
    // —— 拖放变换（#80）：新增 / 移动 / 拖回只动该一条 ——
    {
        const QString sep = k(DockLayout::Key::Separator);
        // 拖放用例显式构造含 4 条分隔线的自定义顺序（出厂布局已无分隔线）。
        const QStringList base = {
            k(DockLayout::Key::Open), sep, k(DockLayout::Key::Overview),
            k(DockLayout::Key::List), sep, k(DockLayout::Key::ZoomOut),
            k(DockLayout::Key::ZoomValue), k(DockLayout::Key::ZoomIn), sep,
            k(DockLayout::Key::Rotate), k(DockLayout::Key::SaveLossless),
            k(DockLayout::Key::Fullscreen), sep, k(DockLayout::Key::Pager),
            k(DockLayout::Key::Lock) };
        CHECK(base.count(sep) == 4);

        // 从可用区拖入一条分隔线：原有四条全部保留（#80 回归点）。
        const QStringList added = DockEdit::insertAt(base, sep, 6);
        CHECK(added.count(sep) == base.count(sep) + 1);
        CHECK(added.size() == base.size() + 1);
        CHECK(added.at(6) == sep);

        // 连续拖入三条（都落在两颗按钮之间）：逐次累加，不互相清除。
        QStringList step = base;
        const QStringList anchors = { k("list"), k("zoom_in"), k("fullscreen") };
        for (int i = 0; i < anchors.size(); ++i) {
            const int at = step.indexOf(anchors.at(i));
            CHECK(at > 0);
            step = DockEdit::insertAt(step, sep, at);
            CHECK(step.count(sep) == base.count(sep) + i + 1);
        }
        CHECK(step.count(sep) == 7);
        // 不相邻的新增分隔线经过 sanitize 也一条不少。
        CHECK(DockLayout::sanitize(step).count(sep) == 7);

        // 预览内移动某一条分隔线：总数不变，只挪走源下标那一条。
        const int src = 1;   // 出厂序第二项就是分隔线
        CHECK(base.at(src) == sep);
        const QStringList moved = DockEdit::insertAt(base, sep, 3, src);
        CHECK(moved.count(sep) == base.count(sep));
        CHECK(moved.at(src) != sep);          // 原位已不是分隔线
        CHECK(moved.at(2) == sep);            // 落点左移一位后插入

        // 预览内移动普通动作：仍是换位，不产生副本。
        const int rotateAt = base.indexOf(k(DockLayout::Key::Rotate));
        CHECK(rotateAt > 0);
        const QStringList rotateMoved = DockEdit::insertAt(
            base, k(DockLayout::Key::Rotate), 0, rotateAt);
        CHECK(rotateMoved.first() == k(DockLayout::Key::Rotate));
        CHECK(rotateMoved.count(k(DockLayout::Key::Rotate)) == 1);
        CHECK(rotateMoved.size() == base.size());

        // 从可用区拖入已有普通动作 = 换位（沿用按命令去重的原规则）。
        const QStringList dedup = DockEdit::insertAt(base, k(DockLayout::Key::List), 0);
        CHECK(dedup.first() == k(DockLayout::Key::List));
        CHECK(dedup.count(k(DockLayout::Key::List)) == 1);
        CHECK(dedup.size() == base.size());

        // 拖回可用区：只删一条分隔线，其它分隔线留在原位。
        const QStringList removed = DockEdit::removeAt(base, src, sep);
        CHECK(removed.count(sep) == base.count(sep) - 1);
        CHECK(removed.size() == base.size() - 1);
        CHECK(removed.at(src) != sep);
        // 下标与 key 不匹配时保持原样，避免误删别的分隔线。
        CHECK(DockEdit::removeAt(base, 2, sep) == base);
        CHECK(DockEdit::removeAt(base, 99, sep) == base);
        CHECK(DockEdit::removeAt(base, -1, sep) == base);

        // 未知 key 不改变顺序。
        CHECK(DockEdit::insertAt(base, QStringLiteral("bogus"), 3) == base);

        // 末尾插入分隔线会被 sanitize 当末尾多余项去掉：直接追加分隔线在默认序
        // 无可见变化是既有清理规则，不是拖放清空（#80 复核结论）。
        CHECK(DockLayout::sanitize(DockEdit::insertAt(base, sep, base.size())).count(sep)
              == base.count(sep));

        // 持久化：多条分隔线序列化往返后不丢、不合并。
        const QStringList custom = { k(DockLayout::Key::Open), sep,
                                     k(DockLayout::Key::List), sep,
                                     k(DockLayout::Key::ZoomOut), sep,
                                     k(DockLayout::Key::Pager), k(DockLayout::Key::Lock) };
        const QString joined = DockLayout::serialize(custom);
        const QStringList reload = DockLayout::sanitize(joined);
        CHECK(reload == custom);
        CHECK(reload.count(sep) == 3);
    }

    // 只接收本窗口的强类型条目。旧拖放字符串及伪造的动作不会被当成命令。
    {
        const QStringList bad = {
            QString(),
            QStringLiteral("add:"),
            QStringLiteral("add:bogus"),
            QStringLiteral("add:OPEN"),
            QStringLiteral("add: open"),
            QStringLiteral("add:lock"),
            QStringLiteral("add:pager"),
            QStringLiteral("move:-1:open"),
            QStringLiteral("move:01:open"),
            QStringLiteral("move:+1:open"),
            QStringLiteral("move:1"),
            QStringLiteral("move:1:open:extra"),
            QStringLiteral("drop:1:open"),
        };
        for (const QString &raw : bad)
            CHECK(!DockEdit::place(DockLayout::defaultOrder(), { raw }, 0));
    }

    // —— insertAt 落点：从可用区拖入已有动作，左右两个方向都不偏格 ——
    {
        const QStringList base = DockLayout::defaultOrder();
        const QString listKey = k(DockLayout::Key::List);
        const QString zoomIn = k(DockLayout::Key::ZoomIn);
        const int srcList = base.indexOf(listKey);
        CHECK(srcList > 0);

        // 向右：落点原本在 zoomin 之前，摘走 list 后落点要跟着左移一格。
        const int dropAt = base.indexOf(zoomIn);
        CHECK(dropAt > srcList);
        const QStringList right = DockEdit::insertAt(base, listKey, dropAt);
        CHECK(right.size() == base.size());
        CHECK(right.indexOf(listKey) == dropAt - 1);
        CHECK(right.at(right.indexOf(listKey) + 1) == zoomIn);

        // 向左：落点在最前，直接插到 0。
        const QString rotate = k(DockLayout::Key::Rotate);
        const QStringList left = DockEdit::insertAt(base, rotate, 0);
        CHECK(left.size() == base.size());
        CHECK(left.first() == rotate);
        CHECK(left.count(rotate) == 1);

        // 预览内移动也按同一落点语义：向右不偏格。
        const QStringList movedRight = DockEdit::insertAt(base, listKey, dropAt, srcList);
        CHECK(movedRight.size() == base.size());
        CHECK(movedRight.at(dropAt - 1) == listKey);
        CHECK(movedRight.at(dropAt) == zoomIn);

        // 伪造/过期 move：下标越界或指向别的项，原样返回（不插也不删）。
        CHECK(DockEdit::insertAt(base, k(DockLayout::Key::Separator), 3, 99) == base);
        CHECK(DockEdit::insertAt(base, k(DockLayout::Key::Separator), 3, 0) == base);
        CHECK(DockEdit::insertAt(base, listKey, 3, 0) == base);

        // 翻页组按现有产品规则可在预览内整体移动，sanitize 不把它拉回原位。
        const int pagerAt = base.indexOf(k(DockLayout::Key::Pager));
        CHECK(pagerAt > 0);
        const QStringList pagerMoved = DockEdit::insertAt(
            base, k(DockLayout::Key::Pager), 0, pagerAt);
        CHECK(pagerMoved.size() == base.size());
        CHECK(pagerMoved.first() == k(DockLayout::Key::Pager));
        CHECK(DockLayout::sanitize(pagerMoved).first() == k(DockLayout::Key::Pager));
    }

    // —— 单击新增分隔线：就近合法槽，没有合法槽不改布局 ——
    {
        const QString sep = k(DockLayout::Key::Separator);
        const QStringList base = DockLayout::defaultOrder();

        // 默认序无分隔线：末尾（锁前）不合法，最近合法槽在 fullscreen 与 pager 之间。
        const int slot = DockEdit::separatorSlot(base, base.size() - 1);
        CHECK(slot == base.indexOf(k(DockLayout::Key::Pager)));
        const QStringList inserted = DockEdit::insertAt(base, sep, slot);
        CHECK(inserted.count(sep) == base.count(sep) + 1);
        // sanitize 不合并、不去尾：确实多出一条可见分隔线。
        const QStringList clean = DockLayout::sanitize(inserted);
        CHECK(clean.count(sep) == base.count(sep) + 1);
        // 不挪无关按钮 / 翻页组 / 锁。
        CHECK(withoutSeparators(clean) == withoutSeparators(base));

        // 自定义序：最近合法槽在 list 与 pager 之间。
        const QStringList custom = { k(DockLayout::Key::Open), k(DockLayout::Key::List),
                                     k(DockLayout::Key::Pager), k(DockLayout::Key::Lock) };
        CHECK(DockEdit::separatorSlot(custom, custom.size() - 1) == 2);

        // 没有合法槽：插哪都会被 sanitize 去掉（首尾 / 相邻 / 锁前）。
        const QStringList noSlot = { sep, k(DockLayout::Key::Pager), k(DockLayout::Key::Lock) };
        CHECK(DockEdit::separatorSlot(noSlot, noSlot.size() - 1) == -1);
        const QStringList noSlot2 = { k(DockLayout::Key::Open), sep,
                                      k(DockLayout::Key::Lock) };
        CHECK(DockEdit::separatorSlot(noSlot2, noSlot2.size() - 1) == -1);
    }
}
} // namespace

int main()
{
    using namespace DockEdit;
    verifyPrimitives();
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
