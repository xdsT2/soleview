; 正式安装器和无安装动作的预览共用这些页面。页面只管理显示与选择。
; 节标识符在 SectionEnd 后才可用，选择与状态函数见 SetupOptions.nsh。
!include "nsDialogs.nsh"
!include "Sections.nsh"
!include "WordFunc.nsh"

!define MUI_ICON "${SRC}\soleview.ico"
!define MUI_UNICON "${SRC}\soleview.ico"
!define MUI_ABORTWARNING
!define MUI_ABORTWARNING_TEXT "要退出 ${APPNAME} 安装向导吗？"
!define MUI_TEXTCOLOR "1C2638"
!define MUI_BGCOLOR "FFFFFF"
!define MUI_CUSTOMFUNCTION_GUIINIT SetupInitFonts
!define SV_INK "192435"
!define SV_HINT "53647A"
!define SV_LINK "1167CF"
!define SV_PAPER "FFFFFF"

ManifestDPIAware true
SetFont "Microsoft YaHei UI" 9
BrandingText "${APPNAME}  ·  ${APPVERSION}"
ShowInstDetails hide
ShowUninstDetails show
InstallButtonText "开始安装(&I)"

Var SVPage
Var SVTitleFont
Var SVHeadingFont
Var SVNoteFont
Var SVIcon
Var SVPreviousDir
Var SVPreviousVersion
Var SVMode
Var SVSummary
Var SVAction
Var SVLaunch
!ifndef BETA_CHANNEL
  Var SVShell
  Var SVShellChanged
!endif
Var SVDesktop
Var SVPano
Var SVLive

!insertmacro MUI_PAGE_INIT
!insertmacro MUI_PAGE_FUNCTION_FULLWINDOW
Page custom SetupWelcome
Page custom SetupOptions
!define MUI_PAGE_HEADER_TEXT "确认安装位置"
!define MUI_PAGE_HEADER_SUBTEXT "检查本次选择，或点「浏览」更换文件夹。"
!define MUI_DIRECTORYPAGE_TEXT_TOP " "
!define MUI_DIRECTORYPAGE_TEXT_DESTINATION "安装到"
!define MUI_PAGE_CUSTOMFUNCTION_SHOW SetupDirectoryShow
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE SetupDirectoryLeave
!insertmacro MUI_PAGE_DIRECTORY
!define MUI_PAGE_HEADER_TEXT "正在安装 ${APPNAME}"
!define MUI_PAGE_HEADER_SUBTEXT "请稍候，安装完成后会显示使用提示。"
!define MUI_INSTFILESPAGE_FINISHHEADER_TEXT "安装完成"
!define MUI_INSTFILESPAGE_FINISHHEADER_SUBTEXT "${APPNAME} 已准备就绪。"
!insertmacro MUI_PAGE_INSTFILES
Page custom SetupFinish SetupFinishLeave
!ifndef SOLEVIEW_PREVIEW
  !define MUI_PAGE_HEADER_TEXT "卸载 ${APPNAME}"
  !define MUI_PAGE_HEADER_SUBTEXT "请先关闭正在使用的 ${APPNAME} 和扩展窗口。"
  !define MUI_UNCONFIRMPAGE_TEXT_TOP "将移除程序、随附组件、快捷方式及安装器登记的系统集成。请检查下方位置，确认后选择「卸载」。"
  !define MUI_UNCONFIRMPAGE_TEXT_LOCATION "卸载位置"
  !insertmacro MUI_UNPAGE_CONFIRM
  !insertmacro MUI_UNPAGE_INSTFILES
!endif
!insertmacro MUI_LANGUAGE "SimpChinese"

; 字体整个向导共用，不随返回上一步重复创建。坐标用对话框单位，跟随系统 DPI。
Function SetupInitFonts
  ; 与 MUI 完成页保持一致，安装成功后直接进入上手引导。
  SetAutoClose true
  CreateFont $SVTitleFont "$(^Font)" 17 700
  CreateFont $SVHeadingFont "$(^Font)" 10 700
  CreateFont $SVNoteFont "$(^Font)" 9 400
FunctionEnd

!macro SVLabel X Y W H TEXT FONT COLOR
  ${NSD_CreateLabel} ${X}u ${Y}u ${W}u ${H}u "${TEXT}"
  Pop $0
  SetCtlColors $0 "${COLOR}" "${SV_PAPER}"
  SendMessage $0 ${WM_SETFONT} ${FONT} 0
!macroend

Function SetupPageBegin
  nsDialogs::Create 1044
  Pop $SVPage
  ${If} $SVPage == error
    MessageBox MB_ICONSTOP|MB_OK "无法显示安装向导。请关闭后重试。" /SD IDOK
    Quit
  ${EndIf}
  SetCtlColors $SVPage "${SV_INK}" "${SV_PAPER}"
  Call muiPageLoadFullWindow
  ${NSD_CreateIcon} 17u 15u 30u 30u ""
  Pop $0
  SetCtlColors $0 "" "${SV_PAPER}"
  LoadAndSetImage /EXERESOURCE /RESIZETOFITWIDTH $0 ${IMAGE_ICON} 0 103 $SVIcon
FunctionEnd

Function SetupPageShow
  nsDialogs::Show
  ${NSD_FreeIcon} $SVIcon
  Call muiPageUnloadFullWindow
FunctionEnd

Function SetupWelcome
  Call SetupDescribe
  Call SetupPageBegin
  !insertmacro SVLabel 57 12 255 23 "$SVAction ${APPNAME}" $SVTitleFont "${SV_INK}"
  !insertmacro SVLabel 58 36 249 14 "$SVSummary" $SVNoteFont "${SV_LINK}"

  ${If} $SVMode == "new"
    !insertmacro SVLabel 18 64 292 15 "从一张图片开始" $SVHeadingFont "${SV_INK}"
    !insertmacro SVLabel 18 83 292 24 "选择桌面快捷方式和扩展功能，再确认安装位置。普通看图只需主程序。" $SVNoteFont "${SV_HINT}"
  ${Else}
    !insertmacro SVLabel 18 64 292 15 "已找到现有版本" $SVHeadingFont "${SV_INK}"
    !insertmacro SVLabel 18 83 292 24 "请先关闭 ${APPNAME} 和扩展窗口。建议沿用原安装位置，避免留下两份程序。" $SVNoteFont "${SV_HINT}"
  ${EndIf}
  !ifdef BETA_CHANNEL
    !insertmacro SVLabel 18 118 292 15 "与正式版分开安装" $SVHeadingFont "${SV_INK}"
    !insertmacro SVLabel 18 137 292 31 "测试版使用单独的文件夹和快捷方式，不登记图片关联，也不添加资源管理器菜单。" $SVNoteFont "${SV_HINT}"
  !else
    !insertmacro SVLabel 18 118 292 15 "保留你的默认看图应用" $SVHeadingFont "${SV_INK}"
    !insertmacro SVLabel 18 137 292 31 "安装后可以在图片的「打开方式」中选择 SoleView。默认应用由你在 Windows 设置中指定。" $SVNoteFont "${SV_HINT}"
  !endif
  Call SetupPageShow
FunctionEnd

Function SetupDirectoryShow
  Call SetupSummarize
  SendMessage $mui.DirectoryPage.Text ${WM_SETTEXT} 0 "STR:$SVSummary"
FunctionEnd

Function SetupFinish
  Call SetupPageBegin
  SendMessage $mui.Button.Next ${WM_SETTEXT} 0 "STR:完成(&F)"
  !insertmacro SVLabel 57 12 254 23 "${APPNAME} 已就绪" $SVTitleFont "${SV_INK}"
  !insertmacro SVLabel 58 36 249 14 "版本 ${APPVERSION}    ·    Windows 64 位" $SVNoteFont "${SV_LINK}"
  !insertmacro SVLabel 18 62 291 15 "打开第一张图片" $SVHeadingFont "${SV_INK}"
  !insertmacro SVLabel 18 80 291 26 "从开始菜单打开 ${APPNAME}，把图片拖进窗口。用左右方向键切换图片，滚动鼠标滚轮缩放。" $SVNoteFont "${SV_HINT}"
  !ifdef BETA_CHANNEL
    !insertmacro SVLabel 18 111 291 15 "随时调整界面" $SVHeadingFont "${SV_INK}"
    !insertmacro SVLabel 18 129 291 27 "在「设置」里可以调整底栏按钮和右键菜单的顺序。测试版不会改动正式版的文件关联。" $SVNoteFont "${SV_HINT}"
  !else
    ${If} $SVShellChanged == 1
      !insertmacro SVLabel 18 111 291 15 "资源管理器扩展已更新" $SVHeadingFont "${SV_INK}"
      !insertmacro SVLabel 18 129 291 27 "已打开的窗口可能还在使用旧版扩展。下次登录 Windows 后即可使用新版。" $SVNoteFont "${SV_HINT}"
    ${Else}
      !insertmacro SVLabel 18 111 291 15 "想让图片默认用 SoleView 打开？" $SVHeadingFont "${SV_INK}"
      !insertmacro SVLabel 18 129 291 27 "在 Windows「设置 → 应用 → 默认应用」中搜索 SoleView，选择要关联的图片格式。" $SVNoteFont "${SV_HINT}"
    ${EndIf}
  !endif
  ${NSD_CreateCheckbox} 18u 162u 290u 16u "完成后以管理员身份打开 ${APPNAME}"
  Pop $SVLaunch
  SetCtlColors $SVLaunch "${SV_INK}" "${SV_PAPER}"
  ${NSD_Uncheck} $SVLaunch
  Call SetupPageShow
FunctionEnd
