; 此文件只由正式安装脚本引入。预览程序不读取注册表、不访问真实安装目录。
!define SV_UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}"

; 先查当前安装器使用的视图，再兼容旧安装器的 64 位视图。残留键不能当作有效安装。
!macro SVFindInstall VIEW
  SetRegView ${VIEW}
  ReadRegStr $0 HKLM "Software\${APPNAME}" "InstallDir"
  ${If} $0 != ""
  ${AndIf} ${FileExists} "$0\soleview.exe"
    StrCpy $SVPreviousDir "$0"
    ReadRegStr $SVPreviousVersion HKLM "${SV_UNINSTALL_KEY}" "DisplayVersion"
  ${EndIf}
!macroend

Function SetupDetect
  !insertmacro SVFindInstall 32
  ${If} $SVPreviousDir == ""
    !insertmacro SVFindInstall 64
  ${EndIf}
  SetRegView 32
  ; 无人值守安装保留原有默认项和 /.pano 行为。交互升级不重新添加已取消的组件。
  ${If} $SVPreviousDir != ""
  ${AndIfNot} ${Silent}
    ${IfNot} ${FileExists} "$DESKTOP\${APPNAME}.lnk"
      !insertmacro UnselectSection ${SEC_DESKTOP}
    ${EndIf}
    ${IfNot} ${FileExists} "$SVPreviousDir\soleview-pano.exe"
      !insertmacro UnselectSection ${SEC_PANO}
    ${EndIf}
    ${IfNot} ${FileExists} "$SVPreviousDir\soleview-live.exe"
      !insertmacro UnselectSection ${SEC_LIVE}
    ${EndIf}
    !ifndef BETA_CHANNEL
      SetRegView 64
      ReadRegStr $0 HKLM "Software\Classes\CLSID\{C9FFAFAD-7C1C-4CCC-A37C-A075ED1F27AF}\InprocServer32" ""
      SetRegView 32
      ${If} $0 == ""
        !insertmacro UnselectSection ${SEC_SHELL}
      ${EndIf}
    !endif
  ${EndIf}
FunctionEnd

Function .onInit
  Call SetupInit
FunctionEnd

; 用 OPEN_EXISTING 测试能否覆盖，既不创建文件也不结束进程。
; 失败时在主安装节首次写入之前停止，静默模式不弹对话框。
!macro SVCheckWritable EXE
  ${If} ${FileExists} "$INSTDIR\${EXE}"
    ${Do}
      System::Call 'kernel32::CreateFileW(w "$INSTDIR\${EXE}", i 0x40000000, i 7, p 0, i 3, i 0, p 0) p .r0'
      ${If} $0 != -1
        System::Call 'kernel32::CloseHandle(p r0)'
        ${ExitDo}
      ${EndIf}
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION \
        "无法更新 ${EXE}。请关闭 ${APPNAME} 和扩展窗口，检查安装目录的写入权限后重试。" \
        /SD IDCANCEL IDRETRY +2
      Abort
    ${Loop}
  ${EndIf}
!macroend

Function SetupCheckFiles
  !insertmacro SVCheckWritable "soleview.exe"
  ${If} ${SectionIsSelected} ${SEC_PANO}
    !insertmacro SVCheckWritable "soleview-pano.exe"
  ${EndIf}
  ${If} ${SectionIsSelected} ${SEC_LIVE}
    !insertmacro SVCheckWritable "soleview-live.exe"
  ${EndIf}
  ClearErrors
FunctionEnd

Function SetupFinishLeave
  ${NSD_GetState} $SVLaunch $0
  ${If} $0 == ${BST_CHECKED}
    SetOutPath "$INSTDIR"
    Exec '"$INSTDIR\soleview.exe"'
  ${EndIf}
FunctionEnd
