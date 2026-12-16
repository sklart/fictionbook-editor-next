!macro FbeNotifyAssociationsChanged
  ; SHCNE_ASSOCCHANGED, SHCNF_IDLIST. Explorer refreshes its association cache.
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
!macroend

!macro FbeSetDocumentIcon CLASS ID
  ReadRegStr $0 SHCTX "Software\Classes\${CLASS}\DefaultIcon" ""
  ${If} $0 == ""
  ${OrIf} $0 == "$INSTDIR\FBE.exe,0"
    WriteRegStr SHCTX "Software\Classes\${CLASS}\DefaultIcon" "" '"$INSTDIR\FBE.exe",-${ID}'
  ${EndIf}
!macroend

!macro FbeUpgradeDocumentIcon EXT PROGID ID
  ; Upgrade existing FBE-owned values even when association setup is unchecked.
  ReadRegStr $0 SHCTX "Software\Classes\${PROGID}\shell\Edit\Command" ""
  ${If} $0 == '"$INSTDIR\FBE.exe" "%1"'
    !insertmacro FbeSetDocumentIcon "${PROGID}" ${ID}
    ReadRegStr $1 SHCTX "Software\Classes\${EXT}" ""
    ReadRegStr $2 HKCU "Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\${EXT}\UserChoice" "ProgId"
    ${If} $2 != ""
    ${AndIf} $2 != "${PROGID}"
      StrCpy $1 ""
    ${EndIf}
    ${If} $1 == "${PROGID}"
      !insertmacro FbeSetDocumentIcon "${EXT}" ${ID}
    ${Else}
      !insertmacro FbeRemoveDocumentIcon "${EXT}" ${ID}
    ${EndIf}
  ${EndIf}
!macroend

!macro FbeRegisterDocument EXT PROGID LABEL ID
  ReadRegStr $0 SHCTX "Software\Classes\${PROGID}\shell\Edit\Command" ""
  ${If} $0 == ""
    ReadRegStr $0 HKCR "${PROGID}\shell\Edit\Command" ""
  ${EndIf}
  ${If} $0 == ""
  ${OrIf} $0 == '"$INSTDIR\FBE.exe" "%1"'
    WriteRegStr SHCTX "Software\Classes\${PROGID}" "" "${LABEL}"
    WriteRegStr SHCTX "Software\Classes\${PROGID}\shell\Edit\Command" "" '"$INSTDIR\FBE.exe" "%1"'
    ${If} "${EXT}" == ".fb2"
      WriteRegStr SHCTX "Software\Classes\${PROGID}\CurVer" "" "${PROGID}"
    ${EndIf}

    ReadRegStr $1 SHCTX "Software\Classes\${EXT}" ""
    ${If} $1 == ""
      ReadRegStr $1 HKCR "${EXT}" ""
    ${EndIf}
    ReadRegStr $2 HKCU "Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\${EXT}\UserChoice" "ProgId"
    ${If} $1 == ""
      ${If} $2 == ""
      ${OrIf} $2 == "${PROGID}"
        WriteRegStr SHCTX "Software\Classes\${EXT}" "" "${PROGID}"
        ReadRegStr $0 SHCTX "Software\Classes\${EXT}" "PerceivedType"
        ${If} $0 == ""
          WriteRegStr SHCTX "Software\Classes\${EXT}" "PerceivedType" "Text"
        ${EndIf}
        ReadRegStr $0 SHCTX "Software\Classes\${EXT}" "Content Type"
        ${If} $0 == ""
          WriteRegStr SHCTX "Software\Classes\${EXT}" "Content Type" "text/xml"
        ${EndIf}
      ${EndIf}
    ${EndIf}
    !insertmacro FbeUpgradeDocumentIcon "${EXT}" "${PROGID}" ${ID}
    WriteRegDWORD ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "AssociationRegistered" 1
  ${EndIf}
!macroend

!macro FbeRemoveDocumentIcon CLASS ID
  ReadRegStr $0 SHCTX "Software\Classes\${CLASS}\DefaultIcon" ""
  ${If} $0 == '"$INSTDIR\FBE.exe",-${ID}'
  ${OrIf} $0 == "$INSTDIR\FBE.exe,0"
    DeleteRegValue SHCTX "Software\Classes\${CLASS}\DefaultIcon" ""
    DeleteRegKey /ifempty SHCTX "Software\Classes\${CLASS}\DefaultIcon"
  ${EndIf}
!macroend

!macro FbeUnregisterDocument EXT PROGID ID PREVIOUS
  !insertmacro FbeRemoveDocumentIcon "${EXT}" ${ID}
  ReadRegStr $0 SHCTX "Software\Classes\${PROGID}\shell\Edit\Command" ""
  ${If} $0 == '"$INSTDIR\FBE.exe" "%1"'
    !insertmacro FbeRemoveDocumentIcon "${PROGID}" ${ID}
    DeleteRegValue SHCTX "Software\Classes\${PROGID}\shell\Edit\Command" ""
    DeleteRegKey /ifempty SHCTX "Software\Classes\${PROGID}\shell\Edit\Command"
    DeleteRegKey /ifempty SHCTX "Software\Classes\${PROGID}\shell\Edit"

    ReadRegStr $0 SHCTX "Software\Classes\${EXT}" ""
    ${If} $0 == "${PROGID}"
      ${If} "${PREVIOUS}" == ""
        DeleteRegValue SHCTX "Software\Classes\${EXT}" ""
      ${Else}
        WriteRegStr SHCTX "Software\Classes\${EXT}" "" "${PREVIOUS}"
      ${EndIf}
    ${EndIf}
  ${EndIf}
!macroend
