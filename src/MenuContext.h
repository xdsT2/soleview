#pragma once

namespace AppMenu {

// 主菜单和设置预览共用一份当前画面的快照，不把临时入口写进菜单布局。
struct Context {
    bool hasImage = false;
    bool livePhoto = false;
    bool animatedGif = false;
    bool panorama = false;
    bool offerBorderless = false;
    bool pictureBorderless = false;
};

} // namespace AppMenu
