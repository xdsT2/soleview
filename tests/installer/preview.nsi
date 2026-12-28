; 单独的非提权界面预览。只编译向导页面和模拟节，绝不引入生产安装/卸载操作。
Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"
!addincludedir "..\..\packaging"
!define SOLEVIEW_PREVIEW
!define SRC "..\..\resources"
!ifndef OUTFILE
  !error "Specify /DOUTFILE=... in the local build directory"
!endif
!ifndef APPVERSION
  !error "Specify /DAPPVERSION=..."
!endif
!ifdef BETA_CHANNEL
  !define APPNAME "SoleView Beta"
!else
  !define APPNAME "SoleView"
!endif
!ifndef MISSING_PANO
  !define SV_HAS_PANO
!endif
!ifndef MISSING_LIVE
  !define SV_HAS_LIVE
!endif
Name "${APPNAME}"
OutFile "${OUTFILE}"
Caption "${APPNAME} 安装向导预览（不会安装）"
RequestExecutionLevel user
InstallDir ""
!include "SetupPages.nsh"

Section "主程序" SEC_MAIN
  SectionIn RO
  AddSize 115000
  DetailPrint "界面预览 · 不写入程序文件或系统设置"
  Sleep 1100
  DetailPrint "模拟安装主程序"
  Sleep 680
SectionEnd
!ifndef BETA_CHANNEL
Section "资源管理器集成" SEC_SHELL
  DetailPrint "模拟添加资源管理器菜单和缩略图"
  Sleep 350
SectionEnd
!endif
Section "桌面快捷方式" SEC_DESKTOP
  DetailPrint "模拟创建桌面快捷方式"
  Sleep 350
SectionEnd
Section "360° 全景查看器" SEC_PANO
  AddSize 3200
  DetailPrint "模拟安装全景查看器"
  Sleep 350
SectionEnd
Section "实况照片查看器" SEC_LIVE
  AddSize 2150
  DetailPrint "模拟安装实况照片查看器"
  Sleep 350
SectionEnd

!include "SetupOptions.nsh"

Function SetupDetect
  StrCpy $SVPreviousDir ""
  StrCpy $SVPreviousVersion ""
  !ifndef BETA_CHANNEL
    StrCpy $SVShellChanged 0
  !endif
  !ifdef PREVIOUS_VERSION
    StrCpy $SVPreviousDir "C:\Example\${APPNAME}"
    StrCpy $SVPreviousVersion "${PREVIOUS_VERSION}"
    !insertmacro UnselectSection ${SEC_DESKTOP}
    !insertmacro UnselectSection ${SEC_LIVE}
  !endif
FunctionEnd

Function .onInit
  Call SetupInit
  ; 仅预览脚本支持静默断言。绝不执行安装节，也不访问传入的 /D 路径。
  ${If} ${Silent}
    SetErrorLevel 0
    !ifdef EXPECT_MODE
      ${If} $SVMode != "${EXPECT_MODE}"
        SetErrorLevel 11
      ${EndIf}
    !endif
    !ifdef EXPECT_DIR
      ${If} $INSTDIR != "${EXPECT_DIR}"
        SetErrorLevel 12
      ${EndIf}
    !else
      ${If} $INSTDIR == ""
        SetErrorLevel 13
      ${EndIf}
    !endif
    !ifdef MISSING_PANO
      ${If} ${SectionIsSelected} ${SEC_PANO}
        SetErrorLevel 14
      ${EndIf}
    !endif
    !ifdef MISSING_LIVE
      ${If} ${SectionIsSelected} ${SEC_LIVE}
        SetErrorLevel 15
      ${EndIf}
    !endif
    Quit
  ${EndIf}
FunctionEnd

Function SetupFinishLeave
  ; 此处不会启动程序。预览时勾选同样不会产生系统操作。
FunctionEnd
