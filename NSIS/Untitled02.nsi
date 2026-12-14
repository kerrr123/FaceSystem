; 该脚本使用 HM VNISEdit 脚本编辑器向导产生

; 安装程序初始定义常量
!define PRODUCT_NAME "人脸识别考勤系统"
!define PRODUCT_VERSION "1.0"
!define PRODUCT_PUBLISHER "杨佳豪"
!define PRODUCT_WEB_SITE "http://www.baidu.com"
!define PRODUCT_DIR_REGKEY "Software\Microsoft\Windows\CurrentVersion\App Paths\AppMainExe.exe"
!define PRODUCT_UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${PRODUCT_NAME}"
!define PRODUCT_UNINST_ROOT_KEY "HKLM"
!define PRODUCT_STARTMENU_REGVAL "NSIS:StartMenuDir"

SetCompressor lzma

; ------ MUI 现代界面定义 (1.67 版本以上兼容) ------
!include "MUI.nsh"

; MUI 预定义常量
!define MUI_ABORTWARNING
!define MUI_ICON "D:\project\qt\face_other_ai\bin\favicon.ico"
!define MUI_UNICON "${NSISDIR}\Contrib\Graphics\Icons\modern-uninstall.ico"

; 欢迎页面
!insertmacro MUI_PAGE_WELCOME
; 许可协议页面
!insertmacro MUI_PAGE_LICENSE "D:\project\qt\face_other_ai\bin\LICENSE.txt"
; 安装目录选择页面
!insertmacro MUI_PAGE_DIRECTORY
; 开始菜单设置页面
var ICONS_GROUP
!define MUI_STARTMENUPAGE_NODISABLE
!define MUI_STARTMENUPAGE_DEFAULTFOLDER "人脸识别考勤系统"
!define MUI_STARTMENUPAGE_REGISTRY_ROOT "${PRODUCT_UNINST_ROOT_KEY}"
!define MUI_STARTMENUPAGE_REGISTRY_KEY "${PRODUCT_UNINST_KEY}"
!define MUI_STARTMENUPAGE_REGISTRY_VALUENAME "${PRODUCT_STARTMENU_REGVAL}"
!insertmacro MUI_PAGE_STARTMENU Application $ICONS_GROUP
; 安装过程页面
!insertmacro MUI_PAGE_INSTFILES
; 安装完成页面
!define MUI_FINISHPAGE_RUN "$INSTDIR\FaceSystem.exe"
!insertmacro MUI_PAGE_FINISH

; 安装卸载过程页面
!insertmacro MUI_UNPAGE_INSTFILES

; 安装界面包含的语言设置
!insertmacro MUI_LANGUAGE "SimpChinese"

; 安装预释放文件
!insertmacro MUI_RESERVEFILE_INSTALLOPTIONS
; ------ MUI 现代界面定义结束 ------

Name "${PRODUCT_NAME} ${PRODUCT_VERSION}"
OutFile "FaceSystem_Setup.exe"
InstallDir "$PROGRAMFILES\FaceSystem"
InstallDirRegKey HKLM "${PRODUCT_UNINST_KEY}" "UninstallString"
ShowInstDetails show
ShowUnInstDetails show
BrandingText " "

Section "MainSection" SEC01
  SetOutPath "$INSTDIR"
  SetOverwrite ifnewer
  File "D:\project\qt\face_other_ai\bin\D3Dcompiler_47.dll"
  SetOutPath "$INSTDIR\data"
  File "D:\project\qt\face_other_ai\bin\data\haarcascade_frontalface_alt2.xml"
  SetOutPath "$INSTDIR"
  File "D:\project\qt\face_other_ai\bin\db_config.ini"
  File "D:\project\qt\face_other_ai\bin\FaceSystem.exe"
  File "D:\project\qt\face_other_ai\bin\FaceSystem.exe.debug"
  File "D:\project\qt\face_other_ai\bin\favicon.ico"
  SetOutPath "$INSTDIR\generic"
  File "D:\project\qt\face_other_ai\bin\generic\qtuiotouchplugin.dll"
  SetOutPath "$INSTDIR\iconengines"
  File "D:\project\qt\face_other_ai\bin\iconengines\qsvgicon.dll"
  SetOutPath "$INSTDIR\imageformats"
  File "D:\project\qt\face_other_ai\bin\imageformats\qgif.dll"
  File "D:\project\qt\face_other_ai\bin\imageformats\qico.dll"
  File "D:\project\qt\face_other_ai\bin\imageformats\qjpeg.dll"
  File "D:\project\qt\face_other_ai\bin\imageformats\qsvg.dll"
  SetOutPath "$INSTDIR"
  File "D:\project\qt\face_other_ai\bin\libcrypto-3-x64.dll"
  File "D:\project\qt\face_other_ai\bin\libgcc_s_seh-1.dll"
  File "D:\project\qt\face_other_ai\bin\libmysql.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_calib3d452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_core452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_dnn452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_face452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_features2d452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_flann452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_gapi452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_highgui452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_imgcodecs452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_imgproc452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_ml452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_objdetect452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_photo452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_stitching452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_video452.dll"
  File "D:\project\qt\face_other_ai\bin\libopencv_videoio452.dll"
  File "D:\project\qt\face_other_ai\bin\libssl-3-x64.dll"
  File "D:\project\qt\face_other_ai\bin\libstdc++-6.dll"
  File "D:\project\qt\face_other_ai\bin\libwinpthread-1.dll"
  File "D:\project\qt\face_other_ai\bin\LICENSE.txt"
  SetOutPath "$INSTDIR\networkinformation"
  File "D:\project\qt\face_other_ai\bin\networkinformation\qnetworklistmanager.dll"
  SetOutPath "$INSTDIR"
  File "D:\project\qt\face_other_ai\bin\opengl32sw.dll"
  SetOutPath "$INSTDIR\platforms"
  File "D:\project\qt\face_other_ai\bin\platforms\qwindows.dll"
  SetOutPath "$INSTDIR"
  File "D:\project\qt\face_other_ai\bin\Qt6Core.dll"
  File "D:\project\qt\face_other_ai\bin\Qt6Gui.dll"
  File "D:\project\qt\face_other_ai\bin\Qt6Network.dll"
  File "D:\project\qt\face_other_ai\bin\Qt6Svg.dll"
  File "D:\project\qt\face_other_ai\bin\Qt6Widgets.dll"
  SetOutPath "$INSTDIR\styles"
  File "D:\project\qt\face_other_ai\bin\styles\qmodernwindowsstyle.dll"
  SetOutPath "$INSTDIR\tls"
  File "D:\project\qt\face_other_ai\bin\tls\qcertonlybackend.dll"
  File "D:\project\qt\face_other_ai\bin\tls\qschannelbackend.dll"
  SetOutPath "$INSTDIR\_obsolete_backup\iconengines"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\iconengines\qsvgicon.dll"
  SetOutPath "$INSTDIR\_obsolete_backup\imageformats"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\imageformats\qgif.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\imageformats\qicns.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\imageformats\qico.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\imageformats\qjpeg.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\imageformats\qsvg.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\imageformats\qtga.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\imageformats\qtiff.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\imageformats\qwbmp.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\imageformats\qwebp.dll"
  SetOutPath "$INSTDIR\_obsolete_backup"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\libEGL.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\libgcc_s_seh-1.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\libGLESv2.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\libstdc++-6.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\libwinpthread-1.dll"
  SetOutPath "$INSTDIR\_obsolete_backup\platforms"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\platforms\qwindows.dll"
  SetOutPath "$INSTDIR\_obsolete_backup"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\Qt5Core.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\Qt5Gui.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\Qt5Svg.dll"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\Qt5Widgets.dll"
  SetOutPath "$INSTDIR\_obsolete_backup\styles"
  File "D:\project\qt\face_other_ai\bin\_obsolete_backup\styles\qwindowsvistastyle.dll"

; 创建开始菜单快捷方式
  !insertmacro MUI_STARTMENU_WRITE_BEGIN Application
  CreateDirectory "$SMPROGRAMS\$ICONS_GROUP"
  CreateShortCut "$SMPROGRAMS\$ICONS_GROUP\人脸识别考勤系统.lnk" "$INSTDIR\FaceSystem.exe"
  CreateShortCut "$DESKTOP\人脸识别考勤系统.lnk" "$INSTDIR\FaceSystem.exe"
  !insertmacro MUI_STARTMENU_WRITE_END
SectionEnd

Section -AdditionalIcons
  SetOutPath $INSTDIR
  !insertmacro MUI_STARTMENU_WRITE_BEGIN Application
  WriteIniStr "$INSTDIR\${PRODUCT_NAME}.url" "InternetShortcut" "URL" "${PRODUCT_WEB_SITE}"
  CreateShortCut "$SMPROGRAMS\$ICONS_GROUP\Website.lnk" "$INSTDIR\${PRODUCT_NAME}.url"
  CreateShortCut "$SMPROGRAMS\$ICONS_GROUP\Uninstall.lnk" "$INSTDIR\uninst.exe"
  !insertmacro MUI_STARTMENU_WRITE_END
SectionEnd

Section -Post
  WriteUninstaller "$INSTDIR\uninst.exe"
  WriteRegStr HKLM "${PRODUCT_DIR_REGKEY}" "" "$INSTDIR\AppMainExe.exe"
  WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "DisplayName" "$(^Name)"
  WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "UninstallString" "$INSTDIR\uninst.exe"
  WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "DisplayIcon" "$INSTDIR\AppMainExe.exe"
  WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "DisplayVersion" "${PRODUCT_VERSION}"
  WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "URLInfoAbout" "${PRODUCT_WEB_SITE}"
  WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "Publisher" "${PRODUCT_PUBLISHER}"
SectionEnd

/******************************
 *  以下是安装程序的卸载部分  *
 ******************************/

Section Uninstall
  !insertmacro MUI_STARTMENU_GETFOLDER "Application" $ICONS_GROUP
  Delete "$INSTDIR\${PRODUCT_NAME}.url"
  Delete "$INSTDIR\uninst.exe"
  Delete "$INSTDIR\_obsolete_backup\styles\qwindowsvistastyle.dll"
  Delete "$INSTDIR\_obsolete_backup\Qt5Widgets.dll"
  Delete "$INSTDIR\_obsolete_backup\Qt5Svg.dll"
  Delete "$INSTDIR\_obsolete_backup\Qt5Gui.dll"
  Delete "$INSTDIR\_obsolete_backup\Qt5Core.dll"
  Delete "$INSTDIR\_obsolete_backup\platforms\qwindows.dll"
  Delete "$INSTDIR\_obsolete_backup\libwinpthread-1.dll"
  Delete "$INSTDIR\_obsolete_backup\libstdc++-6.dll"
  Delete "$INSTDIR\_obsolete_backup\libGLESv2.dll"
  Delete "$INSTDIR\_obsolete_backup\libgcc_s_seh-1.dll"
  Delete "$INSTDIR\_obsolete_backup\libEGL.dll"
  Delete "$INSTDIR\_obsolete_backup\imageformats\qwebp.dll"
  Delete "$INSTDIR\_obsolete_backup\imageformats\qwbmp.dll"
  Delete "$INSTDIR\_obsolete_backup\imageformats\qtiff.dll"
  Delete "$INSTDIR\_obsolete_backup\imageformats\qtga.dll"
  Delete "$INSTDIR\_obsolete_backup\imageformats\qsvg.dll"
  Delete "$INSTDIR\_obsolete_backup\imageformats\qjpeg.dll"
  Delete "$INSTDIR\_obsolete_backup\imageformats\qico.dll"
  Delete "$INSTDIR\_obsolete_backup\imageformats\qicns.dll"
  Delete "$INSTDIR\_obsolete_backup\imageformats\qgif.dll"
  Delete "$INSTDIR\_obsolete_backup\iconengines\qsvgicon.dll"
  Delete "$INSTDIR\tls\qschannelbackend.dll"
  Delete "$INSTDIR\tls\qcertonlybackend.dll"
  Delete "$INSTDIR\styles\qmodernwindowsstyle.dll"
  Delete "$INSTDIR\Qt6Widgets.dll"
  Delete "$INSTDIR\Qt6Svg.dll"
  Delete "$INSTDIR\Qt6Network.dll"
  Delete "$INSTDIR\Qt6Gui.dll"
  Delete "$INSTDIR\Qt6Core.dll"
  Delete "$INSTDIR\platforms\qwindows.dll"
  Delete "$INSTDIR\opengl32sw.dll"
  Delete "$INSTDIR\networkinformation\qnetworklistmanager.dll"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\libwinpthread-1.dll"
  Delete "$INSTDIR\libstdc++-6.dll"
  Delete "$INSTDIR\libssl-3-x64.dll"
  Delete "$INSTDIR\libopencv_videoio452.dll"
  Delete "$INSTDIR\libopencv_video452.dll"
  Delete "$INSTDIR\libopencv_stitching452.dll"
  Delete "$INSTDIR\libopencv_photo452.dll"
  Delete "$INSTDIR\libopencv_objdetect452.dll"
  Delete "$INSTDIR\libopencv_ml452.dll"
  Delete "$INSTDIR\libopencv_imgproc452.dll"
  Delete "$INSTDIR\libopencv_imgcodecs452.dll"
  Delete "$INSTDIR\libopencv_highgui452.dll"
  Delete "$INSTDIR\libopencv_gapi452.dll"
  Delete "$INSTDIR\libopencv_flann452.dll"
  Delete "$INSTDIR\libopencv_features2d452.dll"
  Delete "$INSTDIR\libopencv_face452.dll"
  Delete "$INSTDIR\libopencv_dnn452.dll"
  Delete "$INSTDIR\libopencv_core452.dll"
  Delete "$INSTDIR\libopencv_calib3d452.dll"
  Delete "$INSTDIR\libmysql.dll"
  Delete "$INSTDIR\libgcc_s_seh-1.dll"
  Delete "$INSTDIR\libcrypto-3-x64.dll"
  Delete "$INSTDIR\imageformats\qsvg.dll"
  Delete "$INSTDIR\imageformats\qjpeg.dll"
  Delete "$INSTDIR\imageformats\qico.dll"
  Delete "$INSTDIR\imageformats\qgif.dll"
  Delete "$INSTDIR\iconengines\qsvgicon.dll"
  Delete "$INSTDIR\generic\qtuiotouchplugin.dll"
  Delete "$INSTDIR\favicon.ico"
  Delete "$INSTDIR\FaceSystem.exe.debug"
  Delete "$INSTDIR\FaceSystem.exe"
  Delete "$INSTDIR\db_config.ini"
  Delete "$INSTDIR\data\haarcascade_frontalface_alt2.xml"
  Delete "$INSTDIR\D3Dcompiler_47.dll"
  Delete "$INSTDIR\Example.file"
  Delete "$INSTDIR\AppMainExe.exe"

  Delete "$SMPROGRAMS\$ICONS_GROUP\Uninstall.lnk"
  Delete "$SMPROGRAMS\$ICONS_GROUP\Website.lnk"
  Delete "$DESKTOP\人脸识别考勤系统.lnk"
  Delete "$SMPROGRAMS\$ICONS_GROUP\人脸识别考勤系统.lnk"

  RMDir "$SMPROGRAMS\$ICONS_GROUP"
  RMDir "$INSTDIR\tls"
  RMDir "$INSTDIR\styles"
  RMDir "$INSTDIR\platforms"
  RMDir "$INSTDIR\networkinformation"
  RMDir "$INSTDIR\imageformats"
  RMDir "$INSTDIR\iconengines"
  RMDir "$INSTDIR\generic"
  RMDir "$INSTDIR\data"
  RMDir "$INSTDIR\_obsolete_backup\styles"
  RMDir "$INSTDIR\_obsolete_backup\platforms"
  RMDir "$INSTDIR\_obsolete_backup\imageformats"
  RMDir "$INSTDIR\_obsolete_backup\iconengines"
  RMDir "$INSTDIR\_obsolete_backup"

  RMDir "$INSTDIR"

  DeleteRegKey ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}"
  DeleteRegKey HKLM "${PRODUCT_DIR_REGKEY}"
  SetAutoClose true
SectionEnd

#-- 根据 NSIS 脚本编辑规则，所有 Function 区段必须放置在 Section 区段之后编写，以避免安装程序出现未可预知的问题。--#

Function un.onInit
  MessageBox MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2 "您确实要完全移除 $(^Name) ，及其所有的组件？" IDYES +2
  Abort
FunctionEnd

Function un.onUninstSuccess
  HideWindow
  MessageBox MB_ICONINFORMATION|MB_OK "$(^Name) 已成功地从您的计算机移除。"
FunctionEnd
