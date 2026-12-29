#pragma once

#include <QDateTime>

#include <atomic>
#include <memory>
#include <QHash>
#include <QImage>
#include <QList>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QWidget>

#include "UiStyle.h"   // hud:: 尺寸/材质令牌用于成员默认值
#include "ImagePerf.h"
#include "FileMetaProbe.h"

class QCheckBox;
class QLabel;
class QPushButton;
class QVBoxLayout;
class QHBoxLayout;
class QFrame;
class QScrollArea;
class QTimer;

class HistogramView;
class HudBackdrop;
class HudEffect;
class HudCard;
class PageSegments;
class PerfBar;
class MemBar;

// 图片信息 / 性能 HUD（左上覆盖层，#115 2026-12-16 Apple HIG 定稿原型）。
// 宽度 292px。头部：全宽 Apple 分段控件（信息｜性能）+ 复制全部 + 关闭。
// 信息页：可折叠 RGB+亮度直方图卡片 + 文件 / 相机与参数 / 拍摄时间与位置
//         分组 EXIF 卡片 + 「在地图中查看 ↗」；参数行悬停浮出复制图标，
//         单击整行复制该项值并短暂反馈「✓ 已复制」。
// 性能页：38×22 Apple 蓝开关（性能检测）+ 清理缓存/重新测速按钮 + 四色链路
//         耗时条（信息探测/图像解码/色彩转换/渲染上屏）+ 概览 + 资源占用。
// 材质：深/浅两套 --sv-glass-strong 毛玻璃与发丝描边（HudBackdrop 异步采样节流），
//       开合仍走 HudEffect / hudAnimateShow / hudAnimateDismiss 110ms/85ms。
// 兼容：#115 Wave 1 保持 MainWindow 现有全部公开接口与探针成员不变。
class MetadataPanel : public QWidget
{
    Q_OBJECT
public:
    static constexpr int PanelWidth = UiStyle::apple::main::MetadataPanelWidth;

    explicit MetadataPanel(QWidget *parent = nullptr);

    // knownBytes / knownModified：包内条目没有磁盘 stat 可读，由调用方（ArchiveStore）
    // 从 zip 中央目录注入；knownBytes < 0 表示走 QFileInfo（普通文件路径）。
    void showImage(const QString &path, const QImage &image,
                   qint64 knownBytes = -1, const QDateTime &knownModified = QDateTime(),
                   const QSize &declaredSize = QSize());

    // 右键「复制 EXIF 数据」始终取信息页。面板按钮只复制当前页。
    QString copyText();

    // #53：内容代次失效（目录监视事件 / 外部覆盖）。丢掉已缓存的元数据并推进代次，
    // 浮层可见时立刻按新代次重建（后台重取）；在飞的旧代次结果回来会被丢弃。
    void invalidateFileMeta();

    // 「用小字体显示 EXIF / 文件信息」：键值行 12px ↔ 10px。切换后按最近一次
    // showImage 的入参重建卡片，宽度随之更新。
    void setSmallFont(bool small);
    // 当前字号档位（SET-02 即时预览：设置页开窗时快照运行态用）
    bool smallFont() const { return m_smallFont; }

    // 背板采样源（画布视口）：磨砂开时对它做区域渲染 + 模糊
    void setBackdropSource(QWidget *canvasViewport);

    void setAvailableSize(int w, int h);

    // 显隐语义（Tab/关闭按钮/Esc 统一走这三条路径）：
    //   showHud()  显示并播 110ms 开启动效（减少动效时直接显示）
    //   dismiss()  动画关闭（85ms 淡出）+ 发 closed 同步菜单勾选
    //   hideNow()  需要无动画立即隐藏时使用 + 发 closed
    void showHud();
    void dismiss();
    void hideNow();
    // 关闭动画进行中（report 的 hud= 字段用它判定，85ms 窗口内不算可见）
    bool isClosing() const { return m_closing; }
    bool histFolded() const;

    // 主题切换后重装面板局部 QSS（磨砂设置也可能变了，背板一并重采样）
    void refreshThemeStyle();

    // 验收探针：把面板各层 sizeHint/实际高度写到文件（smoke 命令 metadump）
    void dumpHeights(const QString &path, const QString &tag = QString()) const;

    // 验收探针：直方图折叠开关（smoke 命令 histtoggle 触发 click）
    QPushButton *m_histToggle = nullptr;
    // 验收探针：复制全部参数按钮（smoke 命令 hudcopy 触发 click）
    QPushButton *m_copyBtn = nullptr;

    // —— 性能页（Issue #67）——
    // 0 = 信息页，1 = 性能页。切换只改可见性，不重建信息页内容。
    int page() const { return m_page; }
    void setPage(int index);
    // 段位命中区（面板坐标）：与 HdrPanel 同口径，冒烟探针按它发真实点击。
    QRect segmentGeometry(int index) const;
    // 验收探针：按 segmentGeometry 命中区发真实按下/松开（与鼠标点击同一链路）。
    void clickSegment(int index);
    // 性能数据（MainWindow 在装图完成/重测完成后下发；真实埋点，不估算）。
    void setPerformance(const ImagePerf::Snapshot &snapshot);
    bool perfSampling() const { return m_perfOn; }
    // 验收探针：把当前页、分段几何、各项文本与状态写盘（格式 key=value）。
    QString perfProbeText() const;
    QPushButton *m_perfClearBtn = nullptr;
    QPushButton *m_perfRetestBtn = nullptr;
    QCheckBox *m_perfSwitch = nullptr;

    QSize sizeHint() const override;

signals:
    void closed();
    void copied(bool performance);
    // 单行单击复制：值为复制到剪贴板的单项参数值（Wave 2 可接轻量提示）。
    void valueCopied(const QString &value);
    void heightChanged();   // 直方图折叠/展开改了内容高度（MainWindow 重排浮层几何）
    // 性能页真实动作：清理主帧缓存 / 绕过缓存重新解码 / 采集开关变化。
    void clearCacheRequested();
    void retestRequested();
    void perfSamplingChanged(bool on);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void buildUi();
    void buildInfoPage();
    void buildPerfPage();
    void applyPerfTheme();
    void syncPageVisibility();
    void renderPerformance();
    QString routeText(ImagePerf::Route route) const;
    void ensureContent();
    void clear();
    void rebuildGrid();
    struct Row {
        QString key;
        QString value;
        bool strong = false;   // 文件名 600 字重
    };
    // 追加一张参数卡片；包含行值复制交互与可选地图入口。返回卡片高度。
    int addCard(const QString &title, const QList<Row> &rows,
                const QString &hint = QString(), bool withMap = false);
    void finishLayout();   // 组装完卡片后算宽度/总高
    void updateHeights();  // 确定性总高：标题栏 + 当前页内容高度
    void renderHistogram(const QImage &image);
    void updateFocusProperty(QObject *watched, QEvent *event);
    QString panelQss() const;
    QString performanceText() const;
    void updateCopyButton(bool copied = false);

    QStringList m_copyLines;     // 与界面行序一致的「键: 值」文本（组间为空行）
    QList<int> m_cardHeights;    // 当前信息页动态卡片高度（确定性总高用）

    QWidget *m_body = nullptr;
    QVBoxLayout *m_bodyLayout = nullptr;
    QWidget *m_pageHost = nullptr;
    QScrollArea *m_scroller = nullptr;
    QWidget *m_header = nullptr;
    QWidget *m_infoPage = nullptr;
    QWidget *m_perfPage = nullptr;
    QWidget *m_histCard = nullptr;
    QWidget *m_cardsHost = nullptr;
    QVBoxLayout *m_cardsLayout = nullptr;
    QWidget *m_gridHolder = nullptr;   // 兼容旧探针字段名：指向 m_cardsHost
    QPushButton *m_mapBtn = nullptr;
    QString m_mapUrl;
    QTimer *m_copyFlashTimer = nullptr;

    QWidget *m_histBody = nullptr;
    HistogramView *m_histogram = nullptr;
    // 直方图展开态独立于当前页：切到性能页再切回不改变用户此前的折叠选择。
    bool m_histExpanded = true;

    // —— 性能页（Issue #67）——
    PageSegments *m_segments = nullptr;
    PerfBar *m_perfBar = nullptr;
    MemBar *m_memBar = nullptr;
    QLabel *m_perfStatus = nullptr;
    QLabel *m_perfTotalVal = nullptr;
    QLabel *m_perfRouteVal = nullptr;
    QLabel *m_perfCacheVal = nullptr;
    QLabel *m_perfMemTotal = nullptr;
    QLabel *m_perfCachePoolVal = nullptr;
    QLabel *m_perfLinkVal[5] = {};
    QLabel *m_perfResVal[4] = {};
    QList<QLabel *> m_perfDots;
    int m_page = 0;
    bool m_perfOn = true;                 // 性能检测默认开（轻量时间戳采样）
    ImagePerf::Snapshot m_perf;

    QPointer<QWidget> m_backdropSource;
    HudBackdrop *m_backdrop = nullptr;
    HudEffect *m_effect = nullptr;
    bool m_closing = false;

    int m_contentWidth = PanelWidth;
    int m_fixedHeight = 200;      // 与 updateHeights 的确定性总高同源（sizeHint 用）
    int m_availW = 0;            // MainWindow 下发的窗口可用宽约束（0 = 不约束）
    int m_availH = 0;
    bool m_smallFont = false;    // 键值行字号档位（false=12px，true=10px）
    bool m_contentPending = false;
    QString m_lastPath;          // 最近一次 showImage 的入参（字号切换时重建用）
    QImage m_lastImage;
    QSize m_lastDeclaredSize;   // S3a 巨图：垫底总览不是原图，尺寸由调用方声明
    qint64 m_lastKnownBytes = -1;          // 包内条目的字节数（-1 = 无注入）
    QDateTime m_lastKnownModified;

    // #53：信息浮层的文件元数据（大小 / 修改时间 / DPI / EXIF）要 2 次 stat + 3 次
    // 文件读。本地盘仍在 GUI 线程同步取（行为与耗时不变）；UNC 路径改到独立网络池
    // 后台取，先按「未知」出基础行，结果回来再重建。缓存按「内容代次」失效：每次
    // 新的 showImage 或目录监视事件都会推进代次，旧代次的结果一律丢弃。
    void requestFileMeta(const QString &path);
    void applyFileMeta(const QString &path, quint64 gen, const FileMeta &meta);

    QString m_metaPath;        // m_meta 对应的 UNC 路径（本地路径不走缓存）
    FileMeta m_meta;
    quint64 m_metaGenAtFetch = 0;   // m_meta 是哪个代次取回的
    QString m_metaFetchPath;        // 在飞请求的路径
    quint64 m_metaFetchGen = 0;     // 在飞请求的代次（同路径但代次过期要重投）
    // 内容代次：GUI 与网络池共读。换图 / 目录事件 / 手动失效都自增；排队任务在
    // worker 开头先比代次，过期直接返回、不碰网络。
    std::shared_ptr<std::atomic<quint64>> m_metaGen =
        std::make_shared<std::atomic<quint64>>(0);
};
