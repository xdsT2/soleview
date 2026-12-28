; 必须在所有安装节之后引入。Section 的 SF_SELECTED 是唯一选择状态。
; 点击即更新，返回欢迎页再前进时保留；目录页也会按当前勾选计算磁盘空间。
!macro SVReadChoice CONTROL SECTION
  ${NSD_GetState} ${CONTROL} $1
  ${If} $1 == ${BST_CHECKED}
    !insertmacro SelectSection ${SECTION}
  ${Else}
    !insertmacro UnselectSection ${SECTION}
  ${EndIf}
!macroend

Function SetupSelectionChanged
  Pop $0
  !insertmacro SVReadChoice $SVDesktop ${SEC_DESKTOP}
  !ifndef BETA_CHANNEL
    !insertmacro SVReadChoice $SVShell ${SEC_SHELL}
  !endif
  !insertmacro SVReadChoice $SVPano ${SEC_PANO}
  !insertmacro SVReadChoice $SVLive ${SEC_LIVE}
FunctionEnd

!macro SVChoice CONTROL SECTION Y HINT_Y TITLE HINT
  ${NSD_CreateCheckbox} 18u ${Y}u 290u 14u "${TITLE}"
  Pop ${CONTROL}
  SetCtlColors ${CONTROL} "${SV_INK}" "${SV_PAPER}"
  SendMessage ${CONTROL} ${WM_SETFONT} $SVHeadingFont 0
  ${If} ${SectionIsSelected} ${SECTION}
    ${NSD_Check} ${CONTROL}
  ${EndIf}
  SectionGetFlags ${SECTION} $1
  IntOp $1 $1 & ${SF_RO}
  ${If} $1 != 0
    EnableWindow ${CONTROL} 0
  ${EndIf}
  ${NSD_OnClick} ${CONTROL} SetupSelectionChanged
  !insertmacro SVLabel 30 ${HINT_Y} 280 13 "${HINT}" $SVNoteFont "${SV_HINT}"
!macroend

Function SetupOptions
  Call SetupPageBegin
  !insertmacro SVLabel 57 12 253 23 "选择要安装的功能" $SVTitleFont "${SV_INK}"
  ${If} $SVMode == "new"
    !insertmacro SVLabel 58 36 252 14 "主程序和开始菜单快捷方式将自动安装。" $SVNoteFont "${SV_HINT}"
  ${Else}
    !insertmacro SVLabel 58 36 252 14 "取消勾选只跳过本次安装，已装功能会保留。" $SVNoteFont "${SV_HINT}"
  ${EndIf}
  !insertmacro SVChoice $SVDesktop ${SEC_DESKTOP} 56 71 "桌面快捷方式" "在桌面添加 ${APPNAME} 图标。"
  !ifndef BETA_CHANNEL
    !insertmacro SVChoice $SVShell ${SEC_SHELL} 88 103 "资源管理器集成" "添加图片右键菜单，并为 WebP、PSD 和 PSB 提供缩略图。"
  !endif
  !ifdef SV_HAS_PANO
    !define SV_PANO_HINT "拖动查看 360° 全景照片，自由改变视角。"
  !else
    !define SV_PANO_HINT "此安装包未包含全景组件，可稍后在「设置」中添加。"
  !endif
  !ifdef SV_HAS_LIVE
    !define SV_LIVE_HINT "播放实况照片中的视频片段，挑选并保存单帧。"
  !else
    !define SV_LIVE_HINT "此安装包未包含实况组件，可稍后在「设置」中添加。"
  !endif
  !ifdef BETA_CHANNEL
    !insertmacro SVChoice $SVPano ${SEC_PANO} 88 103 "360° 全景查看器" "${SV_PANO_HINT}"
    !insertmacro SVChoice $SVLive ${SEC_LIVE} 120 135 "实况照片查看器" "${SV_LIVE_HINT}"
    !insertmacro SVLabel 18 163 291 14 "测试版不包含资源管理器集成。" $SVNoteFont "${SV_LINK}"
  !else
    !insertmacro SVChoice $SVPano ${SEC_PANO} 120 135 "360° 全景查看器" "${SV_PANO_HINT}"
    !insertmacro SVChoice $SVLive ${SEC_LIVE} 152 167 "实况照片查看器" "${SV_LIVE_HINT}"
  !endif
  Call SetupPageShow
FunctionEnd

!macro SVSummaryChoice SECTION TITLE
  ${If} ${SectionIsSelected} ${SECTION}
    StrCpy $SVSummary "$SVSummary、${TITLE}"
  ${EndIf}
!macroend

Function SetupSummarize
  StrCpy $SVSummary "本次安装主程序"
  !insertmacro SVSummaryChoice ${SEC_DESKTOP} "桌面快捷方式"
  !ifndef BETA_CHANNEL
    !insertmacro SVSummaryChoice ${SEC_SHELL} "资源管理器集成"
  !endif
  !insertmacro SVSummaryChoice ${SEC_PANO} "全景查看器"
  !insertmacro SVSummaryChoice ${SEC_LIVE} "实况照片查看器"
  StrCpy $SVSummary "$SVSummary。"
  ${If} $SVMode != "new"
    StrCpy $SVSummary "$SVSummary$\r$\n建议沿用原目录。更换位置后，原目录的文件会保留。"
  ${EndIf}
FunctionEnd

; 版本比较只影响提示。安装目录与用户在命令行传入的 /D 分别保存。
Function SetupDescribe
  StrCpy $SVMode "new"
  StrCpy $SVAction "安装"
  StrCpy $SVSummary "版本 ${APPVERSION}    ·    Windows 64 位"
  ${If} $SVPreviousDir != ""
    StrCpy $SVMode "repair"
    StrCpy $SVAction "重新安装"
    ${If} $SVPreviousVersion != ""
      ${VersionCompare} "${APPVERSION}" "$SVPreviousVersion" $0
      ${If} $0 == 1
        StrCpy $SVMode "upgrade"
        StrCpy $SVAction "更新"
      ${ElseIf} $0 == 2
        StrCpy $SVMode "downgrade"
        StrCpy $SVAction "安装旧版"
      ${EndIf}
      ${If} $0 != 0
        StrCpy $SVSummary "当前 $SVPreviousVersion    →    安装 ${APPVERSION}"
      ${EndIf}
    ${EndIf}
  ${EndIf}
FunctionEnd

Function SetupInit
  Call SetupDetect
  Call SetupDescribe
  ; NSIS 去掉 /D= 后把输入保存在 $INSTDIR。仅未指定时应用下面的优先级。
  ${If} $INSTDIR == ""
    ${If} $SVPreviousDir != ""
      StrCpy $INSTDIR "$SVPreviousDir"
    ${Else}
      System::Call 'kernel32::GetDriveTypeW(w "D:\") i .r0'
      ${If} $0 == 3
        StrCpy $INSTDIR "D:\Entertainment\${APPNAME}"
      ${Else}
        StrCpy $INSTDIR "$PROGRAMFILES64\${APPNAME}"
      ${EndIf}
    ${EndIf}
  ${EndIf}

  ; 兼容原有的无人值守安装。缺载荷时连同 /.pano 一起禁用，避免空勾选。
  !ifdef SV_HAS_PANO
    ClearErrors
    ${GetOptions} $CMDLINE "/.pano" $0
    ${IfNot} ${Errors}
      !insertmacro SelectSection ${SEC_PANO}
    ${EndIf}
  !else
    SectionSetFlags ${SEC_PANO} ${SF_RO}
  !endif
  !ifndef SV_HAS_LIVE
    SectionSetFlags ${SEC_LIVE} ${SF_RO}
  !endif
  ClearErrors
FunctionEnd

Function SetupDirectoryLeave
  ${If} $SVMode == "downgrade"
    MessageBox MB_ICONEXCLAMATION|MB_YESNO|MB_DEFBUTTON2 \
      "已安装的 $SVPreviousVersion 比 ${APPVERSION} 更新。旧版可能无法识别新版设置。仍要继续吗？" \
      /SD IDNO IDYES +2
    Abort
  ${EndIf}
FunctionEnd
