import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Fusion as Fusion
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Window
import PRG32Qt

ApplicationWindow {
    id: root
    visible: true
    width: desktopPlatform ? 1100 : Screen.width
    height: desktopPlatform ? 760 : Screen.height
    minimumWidth: desktopPlatform ? 320 : 0
    minimumHeight: desktopPlatform ? 260 : 0
    title: "PRG32"
    property int page: 0 // 0 setup, 1 store, 2 player
    property string searchText: ""
    property string selectedTag: "All"
    property bool splashVisible: true
    property bool documentationFullScreen: false
    readonly property bool useLandscapePlayer: appController.preferredOrientation === "landscape" ||
                                                (appController.preferredOrientation === "auto" && width > height)
    readonly property bool desktopPlatform: Qt.platform.os === "windows" || Qt.platform.os === "osx" ||
                                            Qt.platform.os === "linux"
    readonly property bool mobilePlatform: Qt.platform.os === "ios" || Qt.platform.os === "android"
    readonly property bool gameOnlyFullScreen: page === 2 &&
                                                (tvPlatform || (desktopPlatform && (appController.fullScreen || documentationFullScreen)))
    readonly property bool statusBarsVisible: appController.statusBarsEnabled && !gameOnlyFullScreen
    readonly property int playerHeightUnits: statusBarsVisible ? 240 : 200
    readonly property string codeFont: Qt.platform.os === "osx" ? "Menlo" :
                                       (Qt.platform.os === "windows" ? "Consolas" : "monospace")
    color: "#101216"

    component SetupButton: Fusion.Button {
        Layout.fillWidth: true
        Layout.minimumHeight: 40
        contentItem: Label {
            text: parent.text
            color: parent.enabled ? "#f2f4f8" : "#737985"
            font.bold: true
            verticalAlignment: Text.AlignVCenter
            leftPadding: 14
        }
        background: Rectangle {
            radius: 5
            color: parent.down ? "#313743" : (parent.hovered ? "#282e38" : "#20252d")
            border.color: parent.activeFocus ? "#45c9ff" : "#3b424e"
            border.width: parent.activeFocus ? 2 : 1
        }
    }

    function keyboardMask(key) {
        if (key === Qt.Key_Left || key === Qt.Key_A) return 1
        if (key === Qt.Key_Right || key === Qt.Key_D) return 2
        if (key === Qt.Key_Up || key === Qt.Key_W) return 4
        if (key === Qt.Key_Down || key === Qt.Key_S) return 8
        if (key === Qt.Key_Z || key === Qt.Key_J) return 16
        if (key === Qt.Key_X || key === Qt.Key_K) return 32
        if (key === Qt.Key_Return || key === Qt.Key_Enter || key === Qt.Key_Space ||
                key === Qt.Key_Select) return 64
        // Firmware buttons C, D, L and R (bits 7 to 10). A and D are already directions.
        if (key === Qt.Key_C) return 128
        if (key === Qt.Key_V) return 256
        if (key === Qt.Key_Q) return 512
        if (key === Qt.Key_E) return 1024
        return 0
    }
    function gameTitle(g) { return g.title || g.name || g.id || "Cartridge" }
    function gameIcon(id) { const revision=storeClient.iconRevision; return storeClient.iconUrl(id||"") }
    function tags() {
        let out=["All"], seen={}
        const a=storeClient.cartridges
        for(let i=0;i<a.length;i++) { const t=a[i].tags || []; for(let j=0;j<t.length;j++) if(!seen[t[j]]) {seen[t[j]]=true;out.push(t[j])} }
        return out.sort((a,b)=>a==="All"?-1:(b==="All"?1:a.localeCompare(b)))
    }
    function filteredGames() {
        const q=searchText.toLowerCase(), a=storeClient.cartridges, out=[]
        for(let i=0;i<a.length;i++) { const g=a[i], t=g.tags||[]; if(selectedTag!=="All" && t.indexOf(selectedTag)<0) continue
            const hay=(gameTitle(g)+" "+(g.summary||"")+" "+t.join(" ")).toLowerCase(); if(q.length===0||hay.indexOf(q)>=0) out.push(g) }
        out.sort((a,b)=>gameTitle(a).localeCompare(gameTitle(b))); return out
    }
    function showPlayer() {
        appController.resume()
        page=2
        requestActivate()
        keyboardHandler.forceActiveFocus()
    }
    function showSetup() { appController.pause(); page=0; if(tvPlatform) browseButton.forceActiveFocus() }
    function showStore() { page=1; if(tvPlatform) storeSearch.forceActiveFocus() }
    function applyFullScreen() {
        if (tvPlatform || (desktopPlatform && page === 2 && appController.fullScreen))
            root.showFullScreen()
        else
            root.showNormal()
    }
    function toggleFullScreen() { appController.fullScreen=!appController.fullScreen; applyFullScreen() }
    function exitFullScreen() {
        documentationFullScreen=false
        appController.fullScreen=false
        root.showNormal()
    }

    Item {
        id: keyboardHandler
        anchors.fill: parent
        focus: root.page === 2
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Back || event.key === Qt.Key_Escape) {
                root.showSetup()
                event.accepted=true
                return
            }
            // A key also types its character for prg32_read_key (ABI #179), as a USB keyboard does.
            appController.typeKey(event.key, event.text, event.modifiers)
            const m=root.keyboardMask(event.key)
            if(m){appController.setKeyboardButton(m,true);event.accepted=true}
        }
        // A repeating key is still down; X11 also reports its repeats as releases.
        Keys.onReleased: event => { if(event.isAutoRepeat) return; const m=root.keyboardMask(event.key); if(m){appController.setKeyboardButton(m,false);event.accepted=true} }
    }
    onActiveChanged: if (!active) appController.clearKeyboard()
    Component.onCompleted: {
        if (mobilePlatform)
            Qt.callLater(mobileSafeArea.refresh)
        storeClient.refresh()
        appController.playStartupTone()
        splashTimer.start()
        requestActivate()
        keyboardHandler.forceActiveFocus()
        if (documentationPage.length) {
            splashVisible=false
            if (documentationPage === "store") page=1
            else if (documentationPage === "settings") settingsDialog.open()
            else if (documentationPage === "player-portrait") { appController.preferredOrientation="portrait";showPlayer() }
            else if (documentationPage === "player-landscape") { appController.preferredOrientation="landscape";showPlayer() }
            else if (documentationPage === "player-fullscreen") { documentationFullScreen=true;showPlayer();root.showFullScreen() }
        } else {
            Qt.callLater(applyFullScreen)
        }
    }
    onWidthChanged: if (mobilePlatform) Qt.callLater(mobileSafeArea.refresh)
    onHeightChanged: if (mobilePlatform) Qt.callLater(mobileSafeArea.refresh)
    onPageChanged: Qt.callLater(applyFullScreen)

    Timer {
        interval: 250
        running: root.mobilePlatform
        repeat: true
        onTriggered: mobileSafeArea.refresh()
    }

    Shortcut { sequence:"F11"; enabled:root.desktopPlatform; onActivated:root.toggleFullScreen() }
    Shortcut { sequence:"Ctrl+Meta+F"; enabled:root.desktopPlatform; onActivated:root.toggleFullScreen() }
    Shortcut { sequence:"Escape"; enabled:root.desktopPlatform && root.page === 2; onActivated:root.showSetup() }

    Timer { id:splashTimer; interval:900; repeat:false; onTriggered:root.splashVisible=false }
    FileDialog { id:importDialog; title:"Import PRG32 cartridge"; nameFilters:["PRG32 cartridges (*.prg32)","All files (*)"]; onAccepted: if(appController.loadFile(selectedFile)) root.showPlayer() }
    Dialog { id:settingsDialog; title:"Settings"; modal:true; standardButtons:Dialog.Close; anchors.centerIn:parent; width:Math.min(parent.width-40,600)
        ColumnLayout { anchors.fill:parent; TextField { id:storeField; Layout.fillWidth:true; text:storeClient.baseUrl; placeholderText:"Cartridge Store URL" }
            RowLayout { Button{text:"Test connection";onClicked:{storeClient.baseUrl=storeField.text;storeClient.refresh()}} Button{text:"Restore default";onClicked:{storeClient.resetDefault();storeField.text=storeClient.baseUrl;storeClient.refresh()}} }
            Label { Layout.fillWidth:true; text:storeClient.error.length?storeClient.error:(storeClient.cartridges.length+" cartridges"); wrapMode:Text.Wrap }
            Label { Layout.fillWidth:true; font.bold:true; text:"Multiplayer" }
            TextField { Layout.fillWidth:true; text:appController.multiplayerServerUrl; placeholderText:"Server address: host, host:port or ws(s)://… (empty: public server)"; inputMethodHints:Qt.ImhUrlCharactersOnly
                onEditingFinished:{appController.multiplayerServerUrl=text;text=Qt.binding(function(){return appController.multiplayerServerUrl})} }
            CheckBox { text:"Use a local server first"; checked:appController.multiplayerLocalServer
                onToggled:appController.multiplayerLocalServer=checked }
            Label { Layout.fillWidth:true; wrapMode:Text.Wrap; font.pixelSize:12; text:"Server: "+appController.multiplayerCurrentServer }
            Label { Layout.fillWidth:true; font.bold:true; text:"Player display" }
            ComboBox { id:orientationBox; Layout.fillWidth:true; model:["Auto","Portrait","Landscape"]
                Component.onCompleted:currentIndex=Math.max(0,["auto","portrait","landscape"].indexOf(appController.preferredOrientation))
                onActivated:appController.preferredOrientation=["auto","portrait","landscape"][currentIndex] }
            CheckBox { visible:root.desktopPlatform; text:"Start and play in full screen"; checked:appController.fullScreen
                onToggled:{appController.fullScreen=checked;root.applyFullScreen()} }
            CheckBox { text:"Show top and bottom status bars"; checked:appController.statusBarsEnabled
                onToggled:appController.statusBarsEnabled=checked }
            CheckBox { visible:root.desktopPlatform; text:"Run cartridges in RISC-V debug mode"; checked:appController.debugEnabled
                onToggled:appController.debugEnabled=checked }
            Label { Layout.fillWidth:true; font.bold:true; text:"Performance" }
            ComboBox { id:performanceModeBox; Layout.fillWidth:true; model:["Accurate (ESP32-C6)","Optimal (30 FPS)","Unlimited"]
                Component.onCompleted:currentIndex=Math.max(0,["accurate","optimal","unlimited"].indexOf(appController.performanceMode))
                onActivated:appController.performanceMode=["accurate","optimal","unlimited"][currentIndex] }
            Label { Layout.fillWidth:true; wrapMode:Text.Wrap; font.pixelSize:12; text:"Accurate models cartridge-visible ESP32-C6 work and is the default. Optimal preserves 30 FPS pacing without ESP32-C6 work costs. Unlimited runs as fast as this host permits." }
        }
    }
    Dialog { id:aboutDialog; title:"About PRG32-QT"; modal:true; standardButtons:Dialog.Close; anchors.centerIn:parent; width:Math.min(parent.width-32,620); height:Math.min(parent.height-32,680)
        contentItem:ColumnLayout { spacing:6
            PRG32Image { Layout.alignment:Qt.AlignHCenter; Layout.preferredWidth:Math.min(280,aboutDialog.availableWidth); Layout.preferredHeight:120; source:"qrc:/prg32qt/assets/prg32_logo.png" }
            Label { Layout.fillWidth:true; wrapMode:Text.Wrap; font.pixelSize:12; text:"PRG32-QT "+Qt.application.version+" is the portable Qt/C++ runner for the PRG32 educational RISC-V gaming platform." }
            Label { Layout.fillWidth:true; font.bold:true; text:"Authors" }
            Label { Layout.fillWidth:true; wrapMode:Text.Wrap; font.pixelSize:12; text:"Project lead: Raffaele Montella\nStudent contributors: Simone Boscaglia · Ivan Cafiero" }
            Label { Layout.fillWidth:true; font.bold:true; text:"University and labs" }
            Label { Layout.fillWidth:true; wrapMode:Text.Wrap; font.pixelSize:12; text:"Università degli Studi di Napoli Parthenope. Teaching labs cover console I/O, graphics, sound, timing, scores and multiplayer on ESP32-C6 hardware or QEMU." }
            Label { Layout.fillWidth:true; font.bold:true; text:"License" }
            Label { Layout.fillWidth:true; wrapMode:Text.Wrap; font.pixelSize:12; text:"MIT License · Copyright © 2026 Raffaele Montella" }
        }
    }

    StackLayout {
        anchors.fill:parent
        anchors.leftMargin:root.mobilePlatform ? mobileSafeArea.left : 0
        anchors.topMargin:root.mobilePlatform ? mobileSafeArea.top : 0
        anchors.rightMargin:root.mobilePlatform ? mobileSafeArea.right : 0
        anchors.bottomMargin:root.mobilePlatform ? mobileSafeArea.bottom : 0
        currentIndex:root.page
        // Setup screen
        Rectangle { color:"black"
            ScrollView { id:setupScroll; anchors.fill:parent; contentWidth:availableWidth; contentHeight:setupColumn.implicitHeight; ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
                ColumnLayout { id:setupColumn; width:Math.max(0,Math.min(setupScroll.availableWidth-48,560)); height:implicitHeight; x:(setupScroll.availableWidth-width)/2; spacing:12
                Item { Layout.preferredHeight:22 }
                PRG32Image { Layout.fillWidth:true; Layout.preferredHeight:Math.min(150,setupScroll.availableHeight*.18); source:"qrc:/prg32qt/assets/prg32_logo.png" }
                Label { text:"PRG32 SETUP"; color:"white"; font.family:"monospace"; font.pixelSize:18 }
                Label { Layout.fillWidth:true; text:"PLATFORM: "+Qt.platform.os.toUpperCase()+"\nRUNTIME: RV32IMAC · 30 FPS\nCARTRIDGES: "+storeClient.cartridges.length+"\nIP: "+(appController.deviceIp||"No local IPv4 address")+"\nWEB API: "+(appController.webApiUrl||"Unavailable"); color:"#43d17b"; font.family:"monospace"; wrapMode:Text.WrapAnywhere }
                SetupButton { text:"›  RUN CARTRIDGE"; enabled:appController.running; onClicked:root.showPlayer() }
                SetupButton { visible:appController.performanceAvailable; text:"›  RUN PERFORMANCE TEST"; onClicked:{appController.runPerformanceTest();root.showPlayer()} }
                SetupButton { id:browseButton; focus:tvPlatform && root.page===0; text:"›  BROWSE STORE"; onClicked:root.showStore() }
                SetupButton { text:"›  IMPORT CARTRIDGE"; onClicked:importDialog.open() }
                SetupButton { text:"›  SETTINGS"; onClicked:settingsDialog.open() }
                SetupButton { text:"›  ABOUT PRG32-QT"; onClicked:aboutDialog.open() }
                Label { Layout.fillWidth:true; text:(storeClient.error.length?storeClient.error:appController.status).toUpperCase(); color:"#45c9ff"; wrapMode:Text.Wrap; font.family:"monospace" }
            } }
        }
        // Store browser
        Item { ColumnLayout { anchors.fill:parent; anchors.margins:12; spacing:8
            RowLayout { Layout.fillWidth:true; Button{text:"Setup";onClicked:root.showSetup()} Label{text:"Cartridge Store";color:"#f2f4f8";font.pixelSize:20;font.bold:true} Item{Layout.fillWidth:true} Label{text:filteredGames().length+" / "+storeClient.cartridges.length;color:"#d7dde7"} Button{text:"Refresh";onClicked:storeClient.refresh()} }
            ColumnLayout { Layout.fillWidth:true; spacing:4
                RowLayout { Layout.fillWidth:true; TextField { id:storeSearch; Layout.fillWidth:true; placeholderText:"Search cartridges"; text:root.searchText; onTextChanged:root.searchText=text }
                    ComboBox { id:tagBox; Layout.preferredWidth:Math.min(150,root.width*.35); model:root.tags(); onCurrentTextChanged:root.selectedTag=currentText } }
                RowLayout { Layout.fillWidth:true; Button { text:"Import .prg32"; onClicked:importDialog.open() }
                    Button { text:"Settings"; onClicked:settingsDialog.open() } Item { Layout.fillWidth:true }
                    Label { text:appController.deviceIp||"Offline"; font.pixelSize:11; color:"#43d17b" } }
            }
            ProgressBar { Layout.fillWidth:true; indeterminate:true; visible:storeClient.loading }
            Label { Layout.fillWidth:true; visible:storeClient.error.length>0; text:storeClient.error; color:"tomato"; wrapMode:Text.Wrap }
            ListView { Layout.fillWidth:true; Layout.fillHeight:true; clip:true; spacing:4; model:root.filteredGames()
                delegate:ItemDelegate { width:ListView.view.width; height:78
                    contentItem:RowLayout { spacing:12
                        Rectangle { Layout.preferredWidth:58; Layout.preferredHeight:58; radius:8; color:"#252932"; PRG32Image { anchors.fill:parent; anchors.margins:3; source:root.gameIcon(modelData.id) } }
                        ColumnLayout { Layout.fillWidth:true; Label{text:root.gameTitle(modelData);color:"#f2f4f8";font.bold:true} Label{Layout.fillWidth:true;text:modelData.summary||modelData.id||"";elide:Text.ElideRight;color:"#aeb5c0"} Label{text:(modelData.tags||[]).slice(0,3).join(" · ");color:"#43c8ef";font.pixelSize:11} }
                        Label { text:"PLAY"; color:"#d7dde7"; font.bold:true; font.pixelSize:11 }
                    }
                    onClicked:storeClient.downloadGame(modelData)
                }
            }
            Label { Layout.fillWidth:true; text:storeClient.loading?"Loading…":(appController.status|| (storeClient.cartridges.length+" cartridges")); elide:Text.ElideRight }
        } }
        // Player
        Item { id:playerPage
            Rectangle { anchors.fill:parent; color:"#0d1015" }
            Loader { anchors.fill:parent; anchors.topMargin:root.gameOnlyFullScreen?0:48; anchors.rightMargin:debugPanel.visible?debugPanel.width:0; sourceComponent:root.gameOnlyFullScreen?fullScreenPlayer:(root.useLandscapePlayer?landscapePlayer:portraitPlayer) }
            RowLayout { visible:!root.gameOnlyFullScreen; anchors.left:parent.left; anchors.right:parent.right; anchors.top:parent.top; anchors.margins:6; height:42; z:3
                Button { text:"‹ Setup"; onClicked:root.showSetup() }
                Label { Layout.fillWidth:true; text:appController.cartridgeName; elide:Text.ElideRight; font.bold:true; horizontalAlignment:Text.AlignHCenter }
                Button { visible:appController.performanceAvailable; text:"Performance"; onClicked:appController.runPerformanceTest() }
                Button { visible:root.desktopPlatform; text:appController.fullScreen?"Exit Full Screen":"Full Screen"; onClicked:root.toggleFullScreen() }
            }
            Rectangle { id:debugPanel; visible:root.desktopPlatform && appController.debugEnabled && !root.gameOnlyFullScreen; anchors.top:parent.top; anchors.topMargin:48; anchors.right:parent.right; anchors.bottom:parent.bottom; width:Math.min(parent.width-120,Math.max(430,parent.width*.46)); color:"#11161d"; border.color:"#364452"
                ColumnLayout { anchors.fill:parent; anchors.margins:10; spacing:7
                    RowLayout { Layout.fillWidth:true
                        Label { text:"RV32IMAC DEBUGGER · "+(!appController.paused?"RUNNING":(appController.debugPhase==="idle"?"READY":"PAUSED · "+appController.debugPhase.toUpperCase())); color:"#45c9ff"; font.bold:true; font.family:"monospace" }
                        Item { Layout.fillWidth:true }
                        Fusion.Button { Layout.preferredWidth:52; text:"🐞"; font.pixelSize:18; highlighted:appController.debugInstrumentation
                            Accessible.name:appController.debugInstrumentation?"Disable debugger execution":"Enable debugger execution"
                            ToolTip.visible:hovered
                            ToolTip.text:appController.debugInstrumentation?"Run with debugger":"Run normally with debugger screen visible"
                            onClicked:appController.debugInstrumentation=!appController.debugInstrumentation }
                        Fusion.Button { Layout.preferredWidth:52; text:appController.paused?"▶":"⏸"; font.pixelSize:20
                            Accessible.name:appController.paused?"Resume":"Pause"
                            ToolTip.visible:hovered
                            ToolTip.text:appController.paused?"Resume":"Pause"
                            onClicked:appController.paused?appController.resume():appController.pause() }
                        Fusion.Button { Layout.preferredWidth:52; text:"▶│"; font.pixelSize:18; enabled:appController.running&&appController.debugInstrumentation
                            Accessible.name:"Step one instruction"
                            ToolTip.visible:hovered
                            ToolTip.text:"Step one instruction"
                            onClicked:appController.debugStep() }
                    }
                    RowLayout { Layout.fillWidth:true
                        Label { text:"PLAYBACK SPEED"; color:"#8c98a7"; font.bold:true; font.pixelSize:11 }
                        Fusion.ComboBox { id:debugSpeedBox; Layout.preferredWidth:110; model:["0.01×","0.025×","0.05×","0.1×","0.25×","0.5×","1×","2×","4×"]
                            font.family:root.codeFont
                            Component.onCompleted:currentIndex=Math.max(0,[0.01,0.025,0.05,0.1,0.25,0.5,1,2,4].indexOf(appController.debugSpeed))
                            onActivated:appController.debugSpeed=[0.01,0.025,0.05,0.1,0.25,0.5,1,2,4][currentIndex] }
                        Label { Layout.fillWidth:true; text:"Current: "+appController.debugSpeed+"× · "+Math.max(1,Math.round(33/appController.debugSpeed))+" ms/frame"; color:"#c5ccd6"; font.family:root.codeFont }
                    }
                    RowLayout { Layout.fillWidth:true
                        Label { text:"GO TO"; color:"#8c98a7"; font.bold:true; font.pixelSize:11 }
                        Fusion.Button { text:"Init"; highlighted:appController.debugView==="init"; onClicked:appController.showDebugEntry("init") }
                        Fusion.Button { text:"Update"; highlighted:appController.debugView==="update"; onClicked:appController.showDebugEntry("update") }
                        Fusion.Button { text:"Draw"; highlighted:appController.debugView==="draw"; onClicked:appController.showDebugEntry("draw") }
                        Fusion.Button { text:"PC"; highlighted:appController.debugView==="pc"; onClicked:appController.showDebugEntry("pc") }
                        Item { Layout.fillWidth:true }
                    }
                    Label { text:"ASSEMBLY"; color:"#8c98a7"; font.bold:true; font.pixelSize:11 }
                    ListView { id:assemblyList; Layout.fillWidth:true; Layout.preferredHeight:Math.max(170,parent.height*.34); clip:true; model:appController.debugAssemblyRows
                        delegate:Rectangle { required property var modelData; width:assemblyList.width; height:22; color:modelData.current?"#075985":"transparent"
                            RowLayout { anchors.fill:parent; spacing:5
                                Item { id:gutter; Layout.preferredWidth:34; Layout.fillHeight:true
                                    Rectangle { anchors.left:parent.left; anchors.leftMargin:5; anchors.verticalCenter:parent.verticalCenter; width:11; height:11; radius:width/2
                                        color:modelData.breakpoint?"#ef4444":"transparent"; border.width:modelData.breakpoint?0:(gutterMouse.containsMouse?1:0); border.color:"#ef4444" }
                                    Label { anchors.right:parent.right; anchors.verticalCenter:parent.verticalCenter; text:"▶"; visible:modelData.current; color:"#ffffff"; font.pixelSize:11 }
                                    MouseArea { id:gutterMouse; anchors.fill:parent; hoverEnabled:true; cursorShape:Qt.PointingHandCursor
                                        Accessible.name:(modelData.breakpoint?"Remove":"Add")+" breakpoint at 0x"+modelData.address
                                        onClicked:appController.toggleBreakpoint("0x"+modelData.address) }
                                }
                                Label { Layout.preferredWidth:76; text:modelData.address; color:"#45c9ff"; font.family:root.codeFont; font.pixelSize:13 }
                                Label { Layout.preferredWidth:86; text:modelData.operation; color:"#d987ff"; font.family:root.codeFont; font.pixelSize:13; font.bold:true }
                                Label { Layout.fillWidth:true; text:modelData.operands; color:"#d6dbe3"; font.family:root.codeFont; font.pixelSize:13; elide:Text.ElideRight }
                            }
                        }
                    }
                    Label { text:"REGISTERS · LIVE"; color:"#8c98a7"; font.bold:true; font.pixelSize:11 }
                    TextArea { Layout.fillWidth:true; Layout.preferredHeight:128; text:appController.debugRegisters; readOnly:true; color:"#c8f3d0"; font.family:root.codeFont; font.pixelSize:11; background:Rectangle{color:"#0b0f14";border.color:"#27313c"} }
                    RowLayout { Layout.fillWidth:true
                        Label { text:"MEMORY · LIVE"; color:"#8c98a7"; font.bold:true; font.pixelSize:11 }
                        TextField { id:memoryAddress; Layout.fillWidth:true; text:"0x40800000"; placeholderText:"Guest address"; font.family:root.codeFont; onAccepted:appController.inspectMemory(text,128) }
                        Button { text:"Inspect"; onClicked:appController.inspectMemory(memoryAddress.text,128) }
                    }
                    TextArea { Layout.fillWidth:true; Layout.fillHeight:true; text:appController.debugMemory; readOnly:true; wrapMode:TextEdit.NoWrap; color:"#f0d38a"; font.family:root.codeFont; font.pixelSize:11; background:Rectangle{color:"#0b0f14";border.color:"#27313c"} }
                }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        z: 100
        visible: appController.uploadActive
        color: "#080b10"
        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 560)
            spacing: 18
            Label { Layout.alignment: Qt.AlignHCenter; text: "USB CARTRIDGE UPLOAD"; color: "white"; font.family: root.codeFont; font.pixelSize: 22; font.bold: true }
            Label { Layout.fillWidth: true; text: appController.uploadName; color: "#45c9ff"; font.family: root.codeFont; font.pixelSize: 18; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight }
            Label { Layout.fillWidth: true; text: "TARGET: " + appController.uploadSlot; color: "#f0d38a"; font.family: root.codeFont; horizontalAlignment: Text.AlignHCenter }
            ProgressBar { Layout.fillWidth: true; from: 0; to: 100; value: appController.uploadProgress }
            Label { Layout.fillWidth: true; text: appController.uploadProgress + "%"; color: "white"; font.family: root.codeFont; horizontalAlignment: Text.AlignHCenter }
            Label { Layout.fillWidth: true; text: appController.uploadResult; color: appController.uploadResult.indexOf("FAILED") >= 0 ? "#ff6b6b" : "#43d17b"; font.family: root.codeFont; font.bold: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap }
        }
    }

    Component { id:screenComponent
        Rectangle { color:"black"; radius:10; border.color:Qt.rgba(appController.ledR/255,appController.ledG/255,appController.ledB/255,Math.min(.5,appController.ledIntensity)); border.width:2
            PRG32Frame { anchors.fill:parent; anchors.margins:10; statusBarsEnabled:root.statusBarsVisible; statusText:appController.cartridgeName; framesPerSecond:appController.framesPerSecond; Component.onCompleted:appController.attachFrame(this) }
        }
    }
    Component { id:fullScreenPlayer
        Item {
            Loader { anchors.centerIn:parent; width:Math.min(parent.width,parent.height*320/root.playerHeightUnits); height:width*root.playerHeightUnits/320; sourceComponent:screenComponent }
        }
    }
    Component { id:dpadComponent
        Item { property real threshold:.28
            Rectangle { anchors.centerIn:parent; width:parent.width/3; height:parent.height; radius:10; color:"#3a3e46" }
            Rectangle { anchors.centerIn:parent; width:parent.width; height:parent.height/3; radius:10; color:"#3a3e46" }
            Label {text:"▲";anchors.horizontalCenter:parent.horizontalCenter;anchors.top:parent.top} Label{text:"▼";anchors.horizontalCenter:parent.horizontalCenter;anchors.bottom:parent.bottom} Label{text:"◀";anchors.verticalCenter:parent.verticalCenter;anchors.left:parent.left} Label{text:"▶";anchors.verticalCenter:parent.verticalCenter;anchors.right:parent.right}
            MouseArea { anchors.fill:parent; preventStealing:true; function update(x,y){let dx=(x-width/2)/(width/2),dy=(y-height/2)/(height/2),m=0;if(dx<-threshold)m|=1;if(dx>threshold)m|=2;if(dy<-threshold)m|=4;if(dy>threshold)m|=8;appController.setDirectional(m)} onPressed:p=>update(p.x,p.y); onPositionChanged:p=>update(p.x,p.y); onReleased:appController.setDirectional(0); onCanceled:appController.setDirectional(0) }
        }
    }
    Component { id:actionsComponent
        Item { RoundButton { width:68;height:68;text:"B";anchors.left:parent.left;anchors.bottom:parent.bottom;onPressed:appController.setButton(32,true);onReleased:appController.setButton(32,false) }
            RoundButton { width:72;height:72;text:"A";anchors.right:parent.right;anchors.top:parent.top;onPressed:appController.setButton(16,true);onReleased:appController.setButton(16,false) }
            Row { anchors.horizontalCenter:parent.horizontalCenter;anchors.bottom:parent.top;anchors.bottomMargin:6;spacing:4
                Repeater { model:[{t:"L",m:512},{t:"C",m:128},{t:"D",m:256},{t:"R",m:1024}]
                    RoundButton { required property var modelData; width:44;height:44;text:modelData.t;onPressed:appController.setButton(modelData.m,true);onReleased:appController.setButton(modelData.m,false) } } } }
    }
    component WaveformView: Canvas {
        property var samples: []
        property color traceColor: "#45c9ff"
        onSamplesChanged:requestPaint()
        onWidthChanged:requestPaint()
        onHeightChanged:requestPaint()
        onPaint: {
            const context=getContext("2d")
            context.clearRect(0,0,width,height)
            context.strokeStyle="#27313c"
            context.beginPath();context.moveTo(0,height/2);context.lineTo(width,height/2);context.stroke()
            if(!samples||samples.length<2)return
            context.strokeStyle=traceColor
            context.lineWidth=1.5
            context.beginPath()
            for(let index=0;index<samples.length;index++) {
                const x=index*(width/(samples.length-1)),y=height/2-samples[index]*(height*.44)
                if(index===0)context.moveTo(x,y);else context.lineTo(x,y)
            }
            context.stroke()
        }
    }
    component DebugTelemetry: Rectangle {
        color:"#0b0f14"; border.color:"#364452"; radius:4
        ColumnLayout { anchors.fill:parent; anchors.margins:6; spacing:3
            RowLayout { Layout.fillWidth:true
                Label { text:"INPUT"; color:"#8c98a7"; font.bold:true; font.pixelSize:10 }
                Label { text:appController.telemetryInputMask; color:"#c8f3d0"; font.family:root.codeFont; font.pixelSize:11 }
                Item { Layout.fillWidth:true }
                Label { text:appController.debugInstrumentation?"DEBUG EXECUTION":"REGULAR EXECUTION"; color:appController.debugInstrumentation?"#45c9ff":"#c5ccd6"; font.bold:true; font.pixelSize:10 }
            }
            RowLayout { Layout.fillWidth:true; Layout.preferredHeight:42; spacing:5
                Label { text:"L"; color:"#8c98a7"; font.bold:true }
                WaveformView { Layout.fillWidth:true; Layout.fillHeight:true; samples:appController.telemetryWaveformLeft; traceColor:"#45c9ff" }
                Label { text:"R"; color:"#8c98a7"; font.bold:true }
                WaveformView { Layout.fillWidth:true; Layout.fillHeight:true; samples:appController.telemetryWaveformRight; traceColor:"#d987ff" }
            }
            Label { Layout.fillWidth:true; text:appController.telemetryPerformance; color:"#f0d38a"; font.family:root.codeFont; font.pixelSize:10; elide:Text.ElideRight }
        }
    }
    Component { id:portraitPlayer
        ColumnLayout { anchors.fill:parent; anchors.margins:18; spacing:12
            RowLayout { Layout.fillWidth:true; PRG32Image{source:"qrc:/prg32qt/assets/prg32_logo.png";Layout.preferredWidth:150;Layout.preferredHeight:42} Item{Layout.fillWidth:true} Rectangle{width:9;height:9;radius:5;color:Qt.rgba(appController.ledR/255,appController.ledG/255,appController.ledB/255,Math.max(.15,appController.ledIntensity))} }
            Item { Layout.fillWidth:true; Layout.preferredHeight:Math.min(330,width*root.playerHeightUnits/320+20); Layout.fillHeight:true
                Loader { anchors.centerIn:parent; width:Math.min(parent.width,parent.height*320/root.playerHeightUnits); height:width*root.playerHeightUnits/320; sourceComponent:screenComponent }
            }
            DebugTelemetry { visible:appController.debugEnabled; Layout.fillWidth:true; Layout.preferredHeight:96 }
            RowLayout { Layout.fillWidth:true; Layout.preferredHeight:Math.min(150,Math.max(110,parent.height*.2)); Item{Layout.fillWidth:true;Layout.fillHeight:true;Loader{anchors.centerIn:parent;width:Math.min(130,parent.width);height:Math.min(130,parent.height);sourceComponent:dpadComponent}} Item{Layout.fillWidth:true;Layout.fillHeight:true;Loader{anchors.centerIn:parent;width:Math.min(150,parent.width);height:Math.min(120,parent.height);sourceComponent:actionsComponent}} }
            Button { Layout.alignment:Qt.AlignHCenter; text:"START / SELECT"; onPressed:appController.setButton(64,true);onReleased:appController.setButton(64,false) }
            RowLayout { Layout.fillWidth:true; Label{text:"RV32IMAC · 30 FPS"} Item{Layout.fillWidth:true} Label{text:appController.deviceIp||"Offline"} }
            Label { Layout.alignment:Qt.AlignHCenter; visible:appController.controllerConnected; text:"Controller: "+appController.controllerName; opacity:.7 }
        }
    }
    Component { id:landscapePlayer
        ColumnLayout { anchors.fill:parent; anchors.margins:14; spacing:8
            RowLayout { Layout.fillWidth:true; Layout.fillHeight:true; spacing:12
                ColumnLayout { Layout.preferredWidth:Math.min(190,Math.max(126,parent.width*.16)); Layout.fillHeight:true; Item{Layout.fillHeight:true} PRG32Image{Layout.fillWidth:true;Layout.preferredHeight:60;source:"qrc:/prg32qt/assets/prg32_logo.png"} Loader{Layout.alignment:Qt.AlignHCenter;Layout.preferredWidth:130;Layout.preferredHeight:130;sourceComponent:dpadComponent} Item{Layout.fillHeight:true} }
                ColumnLayout { Layout.fillWidth:true; Layout.fillHeight:true; Item{Layout.fillWidth:true;Layout.fillHeight:true;Loader{anchors.centerIn:parent;width:Math.min(parent.width,parent.height*320/root.playerHeightUnits);height:width*root.playerHeightUnits/320;sourceComponent:screenComponent}} Button{Layout.alignment:Qt.AlignHCenter;text:"START / SELECT";onPressed:appController.setButton(64,true);onReleased:appController.setButton(64,false)} Label{Layout.alignment:Qt.AlignHCenter;Layout.fillWidth:true;horizontalAlignment:Text.AlignHCenter;elide:Text.ElideRight;text:(appController.performanceAvailable?"Performance: "+appController.performanceState+" · ":"")+(appController.deviceIp||"Offline")+" · "+(appController.controllerConnected?appController.controllerName:"30 FPS");opacity:.7} }
                ColumnLayout { Layout.preferredWidth:Math.min(190,Math.max(126,parent.width*.16)); Layout.fillHeight:true; Item{Layout.fillHeight:true} Loader{Layout.alignment:Qt.AlignHCenter;Layout.preferredWidth:150;Layout.preferredHeight:130;sourceComponent:actionsComponent} Label{Layout.alignment:Qt.AlignHCenter;text:"PRG32";font.bold:true} Item{Layout.fillHeight:true} }
            }
            DebugTelemetry { visible:appController.debugEnabled; Layout.fillWidth:true; Layout.preferredHeight:96 }
        }
    }

    Connections { target:appController; function onPlayerRequested(){ root.showPlayer() } function onSetupRequested(){ root.showSetup() } }
    Connections { target:storeClient; function onCartridgeDownloaded(id,data){ if(appController.loadBytes(data,id)) root.showPlayer() } }

    Rectangle { visible:root.splashVisible; anchors.fill:parent; color:"black"; z:100
        ColumnLayout { anchors.centerIn:parent; width:Math.min(parent.width-50,560); PRG32Image{Layout.alignment:Qt.AlignHCenter;Layout.preferredWidth:Math.min(360,parent.width);Layout.preferredHeight:148;source:"qrc:/prg32qt/assets/prg32_logo.png"} Label{Layout.alignment:Qt.AlignHCenter;text:"RISC-V PLAYGROUND";color:"#45c9ff";font.family:"monospace";font.letterSpacing:3} }
    }
}
