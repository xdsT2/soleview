// DOCK-2 底栏三档样式（Floating / Capsule / Edge）映射与几何/档位单测。
// 覆盖：配置键 ↔ 枚举互转与未知值回落；宽档轨道长度、贴底满宽与滑条上限；
// 三档不超可用宽，保留轨道，均不常驻页码。
// #44：翻页两键相邻且统一排在进度区左侧（宽/中/窄三档都要断言）。
// 离屏 QApplication，不依赖真实光标。
#include "ControlBar.h"
#include "DockLayout.h"

#include <QApplication>
#include <QRect>
#include <QRegularExpression>
#include <QString>
#include <QVector>

#include <cstdio>

static int g_failures = 0;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            ++g_failures; \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

using Style = Chrome::ControlBar::Style;

// 岛上条目枚举序（与 ControlBar::Action 一一对应）。
enum IslandAction {
    ActPrev = 11, ActSlider = 12, ActPageValue = 13,
    ActNext = 14, ActLock = 15, ActMore = 16,
};

struct Item {
    int act = 0;
    QRect rect;
};

static bool hasHidden(const QVector<int> &ids, int id)
{
    return ids.contains(id);
}

static QVector<Item> parseItems(const QString &dump)
{
    QVector<Item> out;
    static const QRegularExpression re(QStringLiteral(R"((\d+):(-?\d+),(-?\d+),(-?\d+),(-?\d+))"));
    auto it = re.globalMatch(dump);
    while (it.hasNext()) {
        const auto m = it.next();
        out.push_back({m.captured(1).toInt(),
                       QRect(m.captured(2).toInt(), m.captured(3).toInt(),
                             m.captured(4).toInt(), m.captured(5).toInt())});
    }
    return out;
}

static const Item *findItem(const QVector<Item> &items, int act)
{
    for (const Item &it : items) {
        if (it.act == act) { return &it; }
    }
    return nullptr;
}

// 两枚翻页键相邻：左键右缘到右键左缘之间只留 1–8px 呼吸位。
static void checkNavAdjacent(const QVector<Item> &items)
{
    const Item *prev = findItem(items, ActPrev);
    const Item *next = findItem(items, ActNext);
    CHECK(prev != nullptr);
    CHECK(next != nullptr);
    if (!prev || !next) {
        return;
    }
    const int gap = next->rect.left() - prev->rect.right() - 1;
    CHECK(gap >= 1 && gap <= 8);
    CHECK(next->rect.left() >= prev->rect.right() + 1);
}

static void verifyCustomFit(Style style, bool pending)
{
    Chrome::ControlBar bar;
    bar.setStyle(style);
    bar.setSavePending(pending);
    QStringList full = DockLayout::availablePalette({});
    full.insert(2, QStringLiteral("sep"));
    full.insert(7, QStringLiteral("pager")); // 翻页组可以放在中间
    full.insert(10, QStringLiteral("sep"));
    full.append(QStringLiteral("lock"));
    bar.setButtonLayout(full);

    int previousHidden = full.size();
    for (int width = 160; width <= 1200; width += 3) {
        bar.setAvailableWidth(width);
        // 先取 hiddenKeys，不能依赖先绘制或先访问 layoutDump。
        const auto hidden = bar.hiddenKeys();
        const auto items = parseItems(bar.layoutDump());
        CHECK(bar.buttonLayout() == full);
        CHECK(bar.width() <= width && (style != Style::Edge || bar.width() == width));
        CHECK(hidden.size() <= previousHidden);
        previousHidden = hidden.size();
        CHECK(hidden.isEmpty() == bar.moreButtonRect().isEmpty());
        CHECK(bar.itemRectFor("save_lossless").isValid() == pending);
        CHECK(!hidden.contains("save_lossless"));
        CHECK(findItem(items, ActLock) && items.last().act == ActLock);
        CHECK(findItem(items, ActSlider));
        CHECK(bar.progressRect().width() == bar.trackWidth());
        if (width >= 238)
            CHECK(bar.trackWidth() >= 48);
        checkNavAdjacent(items);
        int end = -1;
        for (const auto &item : items) {
            CHECK(item.rect.isValid() && item.rect.left() > end);
            CHECK(bar.rect().contains(item.rect));
            end = item.rect.right();
        }
        // 有效动作恰好出现一次。普通按钮优先保留左端，更多也保持自定义顺序。
        QStringList expectedHidden;
        for (const QString &key : full) {
            if (DockLayout::kindOf(key) != DockLayout::Kind::Action || key == "save_lossless")
                continue;
            if (bar.itemRectFor(key).isEmpty())
                expectedHidden.append(key);
            else
                CHECK(expectedHidden.isEmpty());
        }
        CHECK(hidden == expectedHidden);
        if (width == 580)
            CHECK(!hidden.isEmpty() && !bar.itemRectFor("open").isEmpty());
    }
    CHECK(bar.hiddenKeys().isEmpty());
    bar.setAvailableWidth(360);
    CHECK(!bar.hiddenKeys().isEmpty() && !bar.itemRectFor("open").isEmpty());
    bar.setAvailableWidth(1250);
    CHECK(bar.hiddenKeys().isEmpty() && bar.buttonLayout() == full);
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    QApplication app(argc, argv);

    // —— 1. 配置键 ↔ 枚举互转；未知 / 空串一律回落 Floating ——
    CHECK(Chrome::ControlBar::styleFromString(QStringLiteral("floating")) == Style::Floating);
    CHECK(Chrome::ControlBar::styleFromString(QStringLiteral("capsule")) == Style::Capsule);
    CHECK(Chrome::ControlBar::styleFromString(QStringLiteral("edge")) == Style::Edge);
    CHECK(Chrome::ControlBar::styleFromString(QStringLiteral("weird")) == Style::Floating);
    CHECK(Chrome::ControlBar::styleFromString(QString()) == Style::Floating);

    CHECK(Chrome::ControlBar::styleKey(Style::Floating) == QStringLiteral("floating"));
    CHECK(Chrome::ControlBar::styleKey(Style::Capsule) == QStringLiteral("capsule"));
    CHECK(Chrome::ControlBar::styleKey(Style::Edge) == QStringLiteral("edge"));
    // 往返一致性
    CHECK(Chrome::ControlBar::styleKey(
              Chrome::ControlBar::styleFromString(QStringLiteral("capsule")))
          == QStringLiteral("capsule"));

    // —— 2. 三样式宽档几何（可用宽 1600，目录 10 张、当前第 3 张）——
    struct Case {
        Style style;
        const char *name;
        int expectTrack;      // 悬浮两档轨道定稿宽；Edge 只校验区间
        int expectWideWidth;  // 悬浮宽档自然宽（#44 换序后重算）；Edge 为 0 表示满宽
        bool filledWidth;     // Edge 宽档背景铺满可用宽
    };
    const Case cases[] = {
        { Style::Floating, "floating", 120, 540, false },
        // #124 第二套长胶囊：宽档轨道 248，自然宽 248 + 420 = 668。
        { Style::Capsule,  "capsule",  248, 668, false },
        { Style::Edge,     "edge",       0,   0, true  },
    };

    for (const Case &c : cases) {
        Chrome::ControlBar bar;
        bar.setStyle(c.style);
        bar.setPage(3, 10);
        CHECK(bar.style() == c.style);

        // 宽档：进宽档、带滑条、不超出可用宽。
        bar.setAvailableWidth(1600);
        CHECK(bar.tierLevel() == 0);
        CHECK(bar.trackWidth() > 0);
        CHECK(bar.width() <= 1600);
        // 宽档全部动作上岛：滑条(9)、页码(10)都不在「更多」隐藏表里。
        CHECK(!hasHidden(bar.hiddenActionIds(), 9));
        CHECK(!hasHidden(bar.hiddenActionIds(), 10));

        // #44 宽档顺序：Prev → Next → 滑条 → 锁定。
        const QVector<Item> wideItems = parseItems(bar.layoutDump());
        checkNavAdjacent(wideItems);
        const Item *prev = findItem(wideItems, ActPrev);
        const Item *next = findItem(wideItems, ActNext);
        const Item *slider = findItem(wideItems, ActSlider);
        const Item *lock = findItem(wideItems, ActLock);
        CHECK(prev != nullptr && next != nullptr && slider != nullptr && lock != nullptr);
        if (prev && next && slider && lock) {
            CHECK(next->rect.left() > prev->rect.right());
            CHECK(slider->rect.left() > next->rect.right());
            CHECK(lock->rect.left() > slider->rect.right());
        }

        if (c.filledWidth) {
            // 贴底宽档：背景铺满窗口宽度；滑条有上限，最大化时两侧留白。
            CHECK(bar.width() == 1600);
            CHECK(bar.trackWidth() <= 320);
            CHECK(bar.trackWidth() >= 120);
            // 最大化更宽窗口：轨道被上限卡住，不再随窗口拉伸到边。
            bar.setAvailableWidth(2560);
            CHECK(bar.tierLevel() == 0);
            CHECK(bar.width() == 2560);
            CHECK(bar.trackWidth() == 320);
        } else {
            // 两套悬浮：自然宽岛，不满铺；轨道长度按各样式定稿。
            CHECK(bar.width() < 1600);
            CHECK(bar.trackWidth() == c.expectTrack);
            CHECK(bar.width() == c.expectWideWidth);
        }

        if (c.style == Style::Capsule) {
            // #124 长胶囊缩到 650 可用宽时按 248/164/108 三档模型进入中档：
            // 轨道固定 164，保留打开/总览/缩略图/更多/翻页/锁，自然宽 415。
            bar.setAvailableWidth(650);
            CHECK(bar.tierLevel() == 1);
            CHECK(bar.trackWidth() == 164);
            CHECK(bar.width() == 415);
            checkNavAdjacent(parseItems(bar.layoutDump()));
        }

        const int mediumThreshold = (c.style == Style::Capsule ? 415 : 323) + 2 * 24;
        for (int available : {540, 458, 360, 240}) {
            bar.setAvailableWidth(available);
            const bool isMed = available >= mediumThreshold;
            CHECK(bar.tierLevel() == (isMed ? 1 : 2));
            const auto items = parseItems(bar.layoutDump());
            checkNavAdjacent(items);
            const auto *next = findItem(items, ActNext);
            const auto *more = findItem(items, ActMore);
            const auto *slider = findItem(items, ActSlider);
            const auto *lock = findItem(items, ActLock);
            CHECK(next && more && slider && lock);
            CHECK(!findItem(items, ActPageValue));
            CHECK(!hasHidden(bar.hiddenActionIds(), 9));
            CHECK(!hasHidden(bar.hiddenActionIds(), 12));
            CHECK(hasHidden(bar.hiddenActionIds(), 3));
            CHECK(hasHidden(bar.hiddenActionIds(), 0) == !isMed);
            const int expectTrack = (c.style == Style::Capsule)
                ? (isMed ? 164 : qMin(108, available - 152))
                : 72;
            const int expectNatural = (isMed ? 251 : 152) + expectTrack;
            CHECK(bar.width() == (c.filledWidth ? available : expectNatural));
            if (next && more && slider && lock) {
                CHECK(more->rect.right() < next->rect.left());
                CHECK(slider->rect.left() > next->rect.right());
                CHECK(slider->rect.width() == expectTrack);
                CHECK(slider->rect == bar.progressRect());
                CHECK(lock->rect.left() > slider->rect.right());
                CHECK(lock->rect.right() < bar.width());
            }
        }
    }

    // —— 3. 6px 回滞：换序后按新自然宽重算阈值，但跨档仍需多 6px 才回宽档 ——
    for (Style style : { Style::Floating, Style::Capsule }) {
        Chrome::ControlBar bar;
        bar.setStyle(style);
        bar.setPage(3, 10);
        // Capsule #124 档位自然宽：宽档 668（248+420）、中档 415（164+251）；
        // Floating 宽档 540（120+420）、中档 323（72+251）。
        const int wideBase = (style == Style::Capsule ? 668 : 540) + 2 * 24;
        const int mediumBase = (style == Style::Capsule ? 415 : 323) + 2 * 24;
        bar.setAvailableWidth(1600);
        CHECK(bar.tierLevel() == 0);
        bar.setAvailableWidth(wideBase + 5);
        CHECK(bar.tierLevel() == 0);              // 已在宽档，低于 +6 仍留宽
        bar.setAvailableWidth(wideBase - 1);
        CHECK(bar.tierLevel() == 1);              // 跌破阈值才降中档
        bar.setAvailableWidth(wideBase + 5);
        CHECK(bar.tierLevel() == 1);              // 中档回宽档要 +6
        bar.setAvailableWidth(wideBase + 6);
        CHECK(bar.tierLevel() == 0);
        bar.setAvailableWidth(mediumBase - 1);
        CHECK(bar.tierLevel() == 2);
        bar.setAvailableWidth(mediumBase + 5);
        CHECK(bar.tierLevel() == 2);              // 窄档回中档同样要 +6
        bar.setAvailableWidth(mediumBase + 6);
        CHECK(bar.tierLevel() == 1);
    }

    // —— 4. 单张图：滑条禁用但几何不崩；多图目录宽档轨道在位 ——
    {
        Chrome::ControlBar bar;
        bar.setStyle(Style::Edge);
        bar.setPage(1, 1);
        bar.setAvailableWidth(1600);
        CHECK(bar.tierLevel() == 0);
        CHECK(bar.width() == 1600);

        bar.setPage(1, 500);
        bar.setAvailableWidth(1600);
        CHECK(bar.trackWidth() > 0);
    }

    for (Style style : { Style::Floating, Style::Capsule, Style::Edge }) {
        verifyCustomFit(style, false);
        verifyCustomFit(style, true);
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "dockstyle.pure: %d 项断言失败\n", g_failures);
        return 1;
    }
    std::printf("dockstyle.pure: OK\n");
    return 0;
}
