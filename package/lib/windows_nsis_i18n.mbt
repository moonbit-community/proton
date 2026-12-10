///|
priv struct NsisTranslation {
  desktop_shortcut : String
  unsafe_install_dir : String
  foreign_install_dir : String
  foreign_uninstall_dir : String
  app_running_prompt : String
  external_instance_prompt : String
}

///|
fn default_nsis_languages() -> Array[String] {
  [
    "English", "SimpChinese", "TradChinese", "Japanese", "Korean", "French", "German",
    "Spanish", "PortugueseBR", "Russian",
  ]
}

///|
fn effective_nsis_languages(plan : PackageSpec) -> Array[String] {
  if plan.nsis_languages.is_empty() {
    default_nsis_languages()
  } else {
    plan.nsis_languages
  }
}

///|
fn nsis_language_symbol(language : String) -> String {
  "${LANG_" + language.to_upper() + "}"
}

///|
fn nsis_translation_for(language : String) -> NsisTranslation {
  match language {
    "SimpChinese" =>
      {
        desktop_shortcut: "创建桌面快捷方式",
        unsafe_install_dir: "请为“$(^Name)”选择专用安装文件夹，不要直接使用磁盘根目录或系统目录。",
        foreign_install_dir: "所选文件夹已包含其他文件。请选择空文件夹或已有的“$(^Name)”安装目录。",
        foreign_uninstall_dir: "当前目录不属于“$(^Name)”受管安装目录，无法自动移除。",
        app_running_prompt: "“$(^Name)”仍在运行。请先退出应用后点击“是”重试，点击“否”强制关闭，或点击“取消”中止。",
        external_instance_prompt: "另一个位置的“$(^Name)”正在运行。请先将其关闭，然后点击“重试”继续。",
      }
    "TradChinese" =>
      {
        desktop_shortcut: "建立桌面捷徑",
        unsafe_install_dir: "請為「$(^Name)」選擇專用安裝資料夾，不要直接使用磁碟根目錄或系統目錄。",
        foreign_install_dir: "所選資料夾已包含其他檔案。請選擇空資料夾或既有的「$(^Name)」安裝目錄。",
        foreign_uninstall_dir: "目前目錄不屬於「$(^Name)」受管安裝目錄，無法自動移除。",
        app_running_prompt: "「$(^Name)」仍在執行。請先結束應用程式後按一下「是」重試，按一下「否」強制關閉，或按一下「取消」中止。",
        external_instance_prompt: "另一個位置的「$(^Name)」正在執行。請先將其關閉，然後按一下「重試」繼續。",
      }
    "Japanese" =>
      {
        desktop_shortcut: "デスクトップにショートカットを作成する",
        unsafe_install_dir: "ドライブのルートやシステム フォルダーではなく、$(^Name) 専用のフォルダーを選択してください。",
        foreign_install_dir: "選択されたフォルダーには別のファイルが含まれています。空のフォルダーまたは既存の $(^Name) インストール先を選択してください。",
        foreign_uninstall_dir: "このフォルダーは $(^Name) のインストール先として確認できないため、自動削除できません。",
        app_running_prompt: "$(^Name) はまだ実行中です。終了してから [はい] をクリックして再試行するか、[いいえ] で強制終了、[キャンセル] で中止してください。",
        external_instance_prompt: "別の場所から $(^Name) が実行されています。終了してから [再試行] をクリックしてください。",
      }
    "Korean" =>
      {
        desktop_shortcut: "바탕 화면에 바로 가기 만들기",
        unsafe_install_dir: "드라이브 루트나 시스템 폴더 대신 $(^Name) 전용 폴더를 선택해 주세요.",
        foreign_install_dir: "선택한 폴더에 다른 파일이 이미 있습니다. 빈 폴더나 기존 $(^Name) 설치 폴더를 선택해 주세요.",
        foreign_uninstall_dir: "이 폴더는 $(^Name) 설치 폴더로 확인되지 않아 자동으로 제거할 수 없습니다.",
        app_running_prompt: "$(^Name)이(가) 아직 실행 중입니다. 종료한 뒤 [예]를 눌러 다시 시도하거나, [아니요]를 눌러 강제 종료, [취소]를 눌러 중단하세요.",
        external_instance_prompt: "다른 위치에서 $(^Name)이(가) 실행 중입니다. 종료한 뒤 [다시 시도]를 눌러 계속하세요.",
      }
    "French" =>
      {
        desktop_shortcut: "Créer un raccourci sur le Bureau",
        unsafe_install_dir: "Choisissez un dossier dédié pour $(^Name) plutôt qu’une racine de lecteur ou un dossier système.",
        foreign_install_dir: "Le dossier sélectionné contient déjà d’autres fichiers. Choisissez un dossier vide ou une installation existante de $(^Name).",
        foreign_uninstall_dir: "Ce dossier n’appartient pas à une installation de $(^Name) et ne peut pas être supprimé automatiquement.",
        app_running_prompt: "$(^Name) est toujours en cours d’exécution. Fermez-le puis cliquez sur Oui pour réessayer, sur Non pour forcer la fermeture, ou sur Annuler pour abandonner.",
        external_instance_prompt: "Une autre copie de $(^Name) est en cours d’exécution. Fermez-la puis cliquez sur Réessayer pour continuer.",
      }
    "German" =>
      {
        desktop_shortcut: "Desktopverknüpfung erstellen",
        unsafe_install_dir: "Wählen Sie einen eigenen Ordner für $(^Name) statt eines Laufwerksstamms oder Systemordners.",
        foreign_install_dir: "Der ausgewählte Ordner enthält bereits andere Dateien. Wählen Sie einen leeren Ordner oder eine bestehende $(^Name)-Installation.",
        foreign_uninstall_dir: "Dieses Verzeichnis gehört zu keiner $(^Name)-Installation und kann nicht automatisch entfernt werden.",
        app_running_prompt: "$(^Name) wird noch ausgeführt. Schließen Sie die Anwendung und klicken Sie auf Ja zum Wiederholen, auf Nein zum Erzwingen des Beendens oder auf Abbrechen.",
        external_instance_prompt: "Eine andere Instanz von $(^Name) wird ausgeführt. Schließen Sie diese und klicken Sie auf Wiederholen, um fortzufahren.",
      }
    "Spanish" =>
      {
        desktop_shortcut: "Crear un acceso directo en el escritorio",
        unsafe_install_dir: "Elija una carpeta dedicada para $(^Name) en lugar de una raíz de unidad o carpeta del sistema.",
        foreign_install_dir: "La carpeta seleccionada ya contiene otros archivos. Elija una carpeta vacía o una instalación existente de $(^Name).",
        foreign_uninstall_dir: "El directorio no pertenece a una instalación de $(^Name) y no se puede eliminar automáticamente.",
        app_running_prompt: "$(^Name) sigue en ejecución. Ciérrelo y haga clic en Sí para reintentar, en No para forzar el cierre o en Cancelar para abortar.",
        external_instance_prompt: "Otra copia de $(^Name) está en ejecución. Ciérrela y haga clic en Reintentar para continuar.",
      }
    "PortugueseBR" | "Portuguese" =>
      {
        desktop_shortcut: "Criar um atalho na área de trabalho",
        unsafe_install_dir: "Escolha uma pasta dedicada para $(^Name) em vez da raiz da unidade ou de uma pasta do sistema.",
        foreign_install_dir: "A pasta selecionada já contém outros arquivos. Escolha uma pasta vazia ou uma instalação existente do $(^Name).",
        foreign_uninstall_dir: "O diretório não pertence a uma instalação do $(^Name) e não pode ser removido automaticamente.",
        app_running_prompt: "O $(^Name) ainda está em execução. Feche-o e clique em Sim para tentar novamente, em Não para forçar o fechamento ou em Cancelar para abortar.",
        external_instance_prompt: "Outra cópia do $(^Name) está em execução. Feche-a e clique em Repetir para continuar.",
      }
    "Russian" =>
      {
        desktop_shortcut: "Создать ярлык на рабочем столе",
        unsafe_install_dir: "Выберите отдельную папку для $(^Name), а не корень диска или системный каталог.",
        foreign_install_dir: "Выбранная папка уже содержит посторонние файлы. Выберите пустую папку или существующую установку $(^Name).",
        foreign_uninstall_dir: "Этот каталог не принадлежит установке $(^Name) и не может быть удалён автоматически.",
        app_running_prompt: "Приложение $(^Name) всё ещё запущено. Закройте его и нажмите «Да» для повтора, «Нет» для принудительного завершения или «Отмена» для прерывания.",
        external_instance_prompt: "Запущена другая копия $(^Name). Закройте её и нажмите «Повтор», чтобы продолжить.",
      }
    _ =>
      {
        desktop_shortcut: "Create a desktop shortcut",
        unsafe_install_dir: "Choose a dedicated folder for $(^Name) instead of a drive or system directory.",
        foreign_install_dir: "The selected folder already contains unrelated files. Choose an empty folder or an existing $(^Name) installation.",
        foreign_uninstall_dir: "The installation directory is not owned by $(^Name) and cannot be removed automatically.",
        app_running_prompt: "$(^Name) is still running. Close it and click Yes to retry, click No to force it to close, or click Cancel to abort.",
        external_instance_prompt: "Another copy of $(^Name) is running. Close it and click Retry to continue.",
      }
  }
}

///|
fn windows_nsis_languages_and_version_script(plan : PackageSpec) -> String {
  let languages = effective_nsis_languages(plan)
  let product = windows_installer_quote(plan.product_name)
  let version = windows_installer_quote(plan.version)
  let copyright = plan.copyright.map(notice => {
    // VIAddVersionKey stores compile-time text. Escape a literal dollar for
    // the preprocessor; doubling it would put two dollars in the PE resource.
    notice
    .replace_all(old="$", new="${U+0024}")
    .replace_all(old="\"", new="$\\\"")
    .replace_all(old="\r", new="$\\r")
    .replace_all(old="\n", new="$\\n")
  })
  let builder = StringBuilder()
  for language in languages {
    builder <+
      $|!insertmacro MUI_LANGUAGE "\{language}"
    builder.write_char('\n')
  }
  builder <+
    $|
    $|VIProductVersion "\{windows_installer_version_quad(plan.version)}"
  builder.write_char('\n')
  for language in languages {
    let symbol = nsis_language_symbol(language)
    builder <+
      $|VIAddVersionKey /LANG=\{symbol} "ProductName" "\{product}"
      $|VIAddVersionKey /LANG=\{symbol} "FileVersion" "\{version}"
      $|VIAddVersionKey /LANG=\{symbol} "ProductVersion" "\{version}"
      $|VIAddVersionKey /LANG=\{symbol} "FileDescription" "\{product} Setup"
    builder.write_char('\n')
    if copyright is Some(value) {
      builder <+
        $|VIAddVersionKey /LANG=\{symbol} "LegalCopyright" "\{value}"
      builder.write_char('\n')
    }
  }
  builder.write_char('\n')
  for language in languages {
    let symbol = nsis_language_symbol(language)
    let strings = nsis_translation_for(language)
    builder <+
      $|LangString ProtonCreateDesktopShortcut \{symbol} "\{strings.desktop_shortcut}"
      $|LangString ProtonUnsafeInstallDir \{symbol} "\{strings.unsafe_install_dir}"
      $|LangString ProtonForeignInstallDir \{symbol} "\{strings.foreign_install_dir}"
      $|LangString ProtonForeignUninstallDir \{symbol} "\{strings.foreign_uninstall_dir}"
      $|LangString ProtonAppRunningPrompt \{symbol} "\{strings.app_running_prompt}"
      $|LangString ProtonExternalInstancePrompt \{symbol} "\{strings.external_instance_prompt}"
    builder.write_char('\n')
  }
  builder.to_string()
}
