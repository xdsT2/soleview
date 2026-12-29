#pragma once

#include <QElapsedTimer>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QVariantAnimation;

namespace Chrome {
class ButtonFeedback;
class TooltipHint;

// ==================== 底部控制岛（44px 长矩形，浮于画布下缘 17px） ====================
class ControlBar : public QWidget
{
    Q_OBJECT
public:
    explicit ControlBar(QWidget *parent = nullptr);

    void setPage(int current, int total);
    // #115：进度滑条悬停 / 拖拽浮标显示「N / Total · 文件名」。
    // 文件名由宿主同步；为空时退化为「N / Total」。
    void setCurrentFileName(const QString &fileName);
    QString currentFileName() const { return m_currentFileName; }
    // 图片总览入口的选中态（总览打开时保持按下样式）。
    void setOverviewActive(bool active);
    // 总览内的分组态：为真时按钮点亮（Filled 图标 + 中性底板）。
    void setGroupingActive(bool active);
    // 「打开」选择器对话框存续期间，本底栏发起按钮保持 Filled（2026-11-25 填充态跟随生命周期单）。
    void setOpenPickerActive(bool active);
    bool isOpenPickerActive() const { return m_openPickerActive; }
    // 取证探针：Open 按钮本地矩形（找不到返回空矩形）。
    QRect openButtonRect() const;
    // 分组按钮的局部矩形（总览打开时该位置是「分组方式」，关闭时是「缩略图栏」），
    // 菜单以上缘对齐它弹出。
    QRect groupButtonRect() const;
    // 滑条局部坐标，供连续翻页加载反馈定位。
    QRect progressRect() const;
    int page() const { return m_page; }
    void setLocked(bool locked);
    bool isLocked() const { return m_locked; }
    // 有待保存的旋转 / 翻转变更（#6）：为真时宽档在旋转钮右侧常驻独立「无损保存」
    // 钮；中 / 窄档收进「更多」菜单。该按钮不参与工具栏自定义排序体系。
    void setSavePending(bool pending);
    bool isSavePending() const { return m_savePending; }
    // 缩放胶囊独立显示（与目录进度无关）。kind: 0=自定义比例 1=原始 100%
    // 2=适合窗口；决定悬停提示（下一步操作）与点击切换语义，文案由 MainWindow 同步。
    void setZoomState(const QString &text, int kind);
    QString zoomText() const { return m_zoomText; }
    int zoomKind() const { return m_zoomKind; }
    // 画布拖动时弱化（不隐藏）。
    void setWeakened(bool weakened);
    bool isWeakened() const { return m_weakened; }
    // 栏内交互 / 进度拖动 / 键盘焦点期间必须保持可见。
    bool keepVisible() const;
    // 依据自然宽度和两侧各 24px 留白换档，回滞 6px。
    void setAvailableWidth(int width);
    int preferredWidth() const { return m_preferredWidth; }
    int trackWidth() const { return m_trackWidth; }
    QRect sliderRect() const;
    // 档位真源：0 宽 / 1 中 / 2 窄。冒烟探针与「更多」菜单内容都读它。
    int tierLevel() const;
    // 当前档位已收进「更多」的动作 id（0 打开 1 总览 2 缩略图/分组 3 缩小
    // 4 倍率 5 放大 6 旋转 7 全屏 8 上一张 9 进度滑杆 10 页码 11 下一张
    // 12 锁定）。宽档返回空。
    QVector<int> hiddenActionIds() const;
    // 「更多」按钮局部矩形（宽档没有该按钮，返回空矩形）。
    QRect moreButtonRect() const;
    // 菜单关闭后把键盘焦点交回「更多」按钮（Esc 关闭同一条路径）。
    void focusMore();
    // 焦点是否停在「更多」上（探针用：验证 Esc 关菜单后焦点回收）。
    bool moreFocusHeld() const;
    // 冒烟取证：档位、可用宽、实际宽、轨道宽、隐藏 id、更多按钮矩形一次一行。
    QString layoutDump() const;

    // 底栏样式（DOCK-2 底栏样式收口，2026-11-29）：
    //   Floating = 现有悬浮控制岛（44px 高、14px 圆角、贴画布下缘 17px 居中）；
    //   Capsule  = 第二种悬浮：全圆角长胶囊、长圆头轨道 + 大圆形滑块，整体居中
    //              悬于窗口下缘（参考《底栏样式-长滑条参考-20261128.png》）；
    //   Edge     = 贴窗口下沿的扁平工具条：无圆角外壳、无投影，背景铺满窗口宽度，
    //              操作区与滑条作为一组整体水平居中，各自限宽，窄窗先压滑条。
    // 三套共用动作、锁定、自动显隐与文件序号，只是外壳、滑条长度与排布不同。
    enum class Style { Floating, Capsule, Edge };
    // 配置键 ↔ 样式枚举互转；未知字符串一律回落 Floating（与 Config::dockStyle 口径一致）。
    static Style styleFromString(const QString &key);
    static QString styleKey(Style style);
    void setStyle(Style style);
    Style style() const { return m_style; }

    // 冒烟取证：合成 hover / pressed（不依赖真实光标）。
    void probeHover(int index);
    void probePress(int index);

    // —— #9 底栏自定义（2026-11-29 定稿）——
    // 空列表 = 出厂布局，渲染走 defaultItems 分支，保证默认观感逐像素不变；
    // 非空时按 DockLayout 的顺序表排布，分隔线是布局元素，翻页组整体不拆。
    void setButtonLayout(const QStringList &keys);
    QStringList buttonLayout() const;      // 当前生效顺序（默认时返回出厂表）
    bool hasCustomLayout() const { return !m_layoutKeys.isEmpty(); }
    // 自定义布局下被收进「更多」的 key（默认布局返回空，仍走 hiddenActionIds）。
    QStringList hiddenKeys() const;
    // 取证：按 key 取当前可见项的局部矩形（找不到返回空）。
    QRect itemRectFor(const QString &key) const;
    // 取证：可见项 key 序列，逗号分隔。
    QString buttonLayoutDump() const;

signals:
    void openClicked();
    void listClicked();
    void overviewClicked();
    // 总览内的「分组方式」入口（与「缩略图栏」同位置，按总览状态切换）
    void groupByClicked();
    void zoomInClicked();
    void zoomOutClicked();
    void zoomToggleClicked();   // 缩放胶囊：100% ↔ 适合窗口 循环切换
    void rotateLeftClicked();
    void rotateRightClicked();
    // 独立「无损保存」按钮（#6）：只写方向元数据、不重编码；不挂工具栏排序体系。
    void saveLosslessClicked();
    void fullscreenClicked();
    void lockToggled();
    void prevClicked();
    void nextClicked();
    void prev10Clicked();
    void next10Clicked();
    void prevFolderClicked();
    void nextFolderClicked();
    void pageRequested(int index);
    void pagePreviewRequested(int index);
    void pageHistoryRequested(const QPoint &anchor);
    // 自定义布局里的普通命令按钮：key 交给宿主换算成已有命令，不新增命令体系。
    void commandRequested(const QString &key);
    // 已收进「更多」的命令集合需要弹菜单：宿主在此锚点上方弹出，内容由
    // hiddenActionIds() 决定。点击/键盘激活同一入口。
    void moreClicked(const QPoint &globalPos);
    // 档位变化（0 宽 / 1 中 / 2 窄）。宿主据此决定动图播放栏是否让位给「更多」。
    void tierChanged(int level);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    // 底栏内的右键由本栏自己消化：右键语义在 mousePressEvent 里按动作分发
    // （旋转顺时针 / 上一张·下一张跨 10 张），松开右键产生的 QContextMenuEvent
    // 不得冒泡到主窗口弹出画布右键菜单。
    void contextMenuEvent(QContextMenuEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    // 同 TopBar：底岛有键盘焦点时方向键用于按钮导航，不触发翻页快捷键。
    bool event(QEvent *event) override;

private:
    enum class Action {
        None, Open, List, GroupBy, Overview, ZoomOut, ZoomValue, ZoomIn,
        Rotate, SaveLossless, Fullscreen, Prev, PageSlider, PageValue, Next, Lock, More,
        Command, Separator
    };
    struct Item {
        Action action = Action::None;
        QRect rect;
        QString key;        // 自定义布局的语义 key（默认布局为空）
    };
    // 中档收起缩放、旋转和全屏，窄档再收起打开、总览、胶片。
    enum class Tier { Wide, Medium, Narrow };

    const QVector<Item> &items() const { return m_items; }
    QVector<Item> defaultItems(Tier tier, int trackWidth) const;
    QVector<Item> customItems(const QStringList &keys, int trackWidth, bool more) const;
    Action actionForKey(const QString &key) const;
    static int naturalWidth(const QVector<Item> &items);
    Tier resolveTier(int availableWidth) const;
    void recomputeWidth();
    QVector<Item> fitCustomItems(int targetTrack);
    void syncInputState(const QVector<Item> &next);
    int hitIndex(const QPoint &pos) const;
    void activate(Action action, Qt::MouseButton button, const QString &key = QString());
    void moveFocus(int step);
    void applyPageFromX(int x);
    int sliderPageFromX(int x) const;
    qreal sliderInset() const;
    void showCapsulePageWhileDragging();
    QString tipText(Action action) const;
    QString keyTip(const QString &key) const;
    bool sliderEnabled() const { return m_pageCount >= 2; }
    int clampedPage(int page) const;

    int m_hover = -1;
    int m_press = -1;
    bool m_dragging = false;
    bool m_overviewActive = false;
    bool m_groupingActive = false;   // 总览内已按日期/大小分组（按钮点亮）
    bool m_openPickerActive = false;  // 「打开」选择器存续期间本按钮保持 Filled
    QElapsedTimer m_previewClock;
    bool m_locked = false;
    bool m_weakened = false;
    bool m_savePending = false;   // #6：有待无损写回的几何变更
    int m_page = 1;              // 1-based 当前页
    int m_pageCount = 0;         // 0 = 未打开；1 = 单张（滑杆禁用）
    QString m_currentFileName;   // #115：滑条浮标里的当前文件名
    QPointF m_capsulePointer{-1, -1};
    QString m_zoomText = QStringLiteral("100%");
    int m_zoomKind = 1;          // 0=自定义比例 1=原始 100% 2=适合窗口
    // 档位文字交叉淡化：胶囊宽度固定，只做内容淡化，不做伸缩。
    QString m_prevZoomText;
    QVariantAnimation *m_zoomFade = nullptr;
    int m_availableWidth = 2000;
    int m_preferredWidth = 0;
    int m_trackWidth = 188;
    QVector<Item> m_items; // 重排时一次生成，绘制、键盘导航、鼠标命中共用。
    Tier m_tier = Tier::Wide;
    Style m_style = Style::Floating;
    QStringList m_layoutKeys;   // 空 = 出厂布局
    QStringList m_hiddenKeys;   // 自定义布局下收进「更多」的 key
    bool m_tierResolved = false;
    ButtonFeedback *m_feedback = nullptr;
    TooltipHint *m_tip = nullptr;
    int m_focus = -1;
    bool m_keyboardFocus = false;
};

} // namespace Chrome
