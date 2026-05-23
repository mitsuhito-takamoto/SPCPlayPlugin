#include "PluginEditor.h"

SPCPlayEditor::SPCPlayEditor(SPCPlayProcessor& p)
    : AudioProcessorEditor(&p), processor(p), progressBar(progressVal)
{
    setSize(460, 615);

    // --- COM ポート ---
    addAndMakeVisible(labelPort);
    addAndMakeVisible(comboPort);
    refreshPortList();

    addAndMakeVisible(btnRefresh);
    btnRefresh.onClick = [this] { refreshPortList(); };

    addAndMakeVisible(btnConnect);
    btnConnect.onClick = [this]
    {
        if (processor.isSerialConnected())
            processor.disconnectSerial();
        else
        {
            auto port = comboPort.getText();
            if (port.isEmpty()) return;
            processor.connectSerial(port);
        }
    };

    addAndMakeVisible(labelStatus);
    labelStatus.setJustificationType(juce::Justification::centredLeft);

    // --- MIDI デバイス ---
    addAndMakeVisible(labelMidi);
    addAndMakeVisible(comboMidi);
    refreshMidiList();

    addAndMakeVisible(btnMidiRefresh);
    btnMidiRefresh.onClick = [this] { refreshMidiList(); };

    addAndMakeVisible(btnMidiOpen);
    btnMidiOpen.onClick = [this]
    {
        if (processor.isMidiDeviceOpen())
        {
            processor.closeMidiDevice();
        }
        else
        {
            int idx = comboMidi.getSelectedItemIndex();
            if (idx >= 0 && idx < midiDevices.size())
                processor.openMidiDevice(midiDevices[idx].identifier);
        }
    };

    addAndMakeVisible(labelMidiStatus);
    labelMidiStatus.setJustificationType(juce::Justification::centredLeft);

    // --- SPC 初期化 ---
    addAndMakeVisible(labelSpc);

    addAndMakeVisible(editSpcPath);
    editSpcPath.setReadOnly(false);
    {
        auto repoRoot = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                            .getParentDirectory()
                            .getParentDirectory()
                            .getParentDirectory()
                            .getParentDirectory()
                            .getParentDirectory();
        auto spcFile = repoRoot.getParentDirectory().getChildFile("spc700/custom_driver.spc");
        editSpcPath.setText(spcFile.getFullPathName());
    }

    addAndMakeVisible(btnBrowse);
    btnBrowse.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser>("Driver SPC を選択", juce::File{}, "*.spc");
        fileChooser->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc) {
                auto result = fc.getResult();
                if (result.existsAsFile())
                    editSpcPath.setText(result.getFullPathName());
            });
    };

    addAndMakeVisible(labelGameSpc);
    addAndMakeVisible(editGameSpcPath);
    editGameSpcPath.setReadOnly(false);

    addAndMakeVisible(btnBrowseGame);
    btnBrowseGame.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser>("Instrument SPC を選択", juce::File{}, "*.spc");
        fileChooser->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc) {
                auto result = fc.getResult();
                if (result.existsAsFile())
                    editGameSpcPath.setText(result.getFullPathName());
            });
    };

    addAndMakeVisible(btnInit);
    btnInit.onClick = [this]
    {
        if (!processor.isSerialConnected())
        {
            labelInit.setText("先にシリアルポートに接続してください", juce::dontSendNotification);
            return;
        }
        processor.startInit(editSpcPath.getText(), editGameSpcPath.getText());
    };

    addAndMakeVisible(labelInit);
    labelInit.setMinimumHorizontalScale(1.0f);                     // 水平圧縮禁止 → 折り返しを促す
    labelInit.setJustificationType(juce::Justification::topLeft);  // 複数行は左上から
    addAndMakeVisible(progressBar);

    // --- パラメータ ---
    addAndMakeVisible(labelSrcn);
    addAndMakeVisible(comboSrcn);
    comboSrcn.onChange = [this]
    {
        int idx = comboSrcn.getSelectedItemIndex();
        if (idx >= 0 && idx < voiceEntries.size())
        {
            const auto& e = voiceEntries[idx];
            *processor.paramSrcn  = e.srcn;
            *processor.paramAdsr1 = e.adsr1;
            *processor.paramAdsr2 = e.adsr2;
            sliderAdsr1.setValue(e.adsr1, juce::dontSendNotification);
            sliderAdsr2.setValue(e.adsr2, juce::dontSendNotification);
        }
    };
    // ゲーム SPC が変わったらボイスリストを更新
    editGameSpcPath.onTextChange = [this]
    {
        populateVoiceCombo(editGameSpcPath.getText());
    };
    populateVoiceCombo({});

    addAndMakeVisible(labelAdsr1);
    addAndMakeVisible(sliderAdsr1);
    sliderAdsr1.setRange(0, 255, 1);
    sliderAdsr1.setValue(*processor.paramAdsr1);
    sliderAdsr1.setSliderStyle(juce::Slider::LinearHorizontal);
    sliderAdsr1.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 20);
    sliderAdsr1.onValueChange = [this] { *processor.paramAdsr1 = (int)sliderAdsr1.getValue(); };

    addAndMakeVisible(labelAdsr2);
    addAndMakeVisible(sliderAdsr2);
    sliderAdsr2.setRange(0, 255, 1);
    sliderAdsr2.setValue(*processor.paramAdsr2);
    sliderAdsr2.setSliderStyle(juce::Slider::LinearHorizontal);
    sliderAdsr2.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 20);
    sliderAdsr2.onValueChange = [this] { *processor.paramAdsr2 = (int)sliderAdsr2.getValue(); };

    // --- ログ ---
    addAndMakeVisible(logArea);
    logArea.setMultiLine(true);
    logArea.setReadOnly(true);
    logArea.setScrollbarsShown(true);
    logArea.applyFontToAllText(juce::Font(juce::FontOptions().withName(juce::Font::getDefaultMonospacedFontName()).withHeight(11.0f)));
    logArea.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff1a1a1a));
    logArea.setColour(juce::TextEditor::textColourId,       juce::Colours::lightgreen);

    startTimer(500);
}

SPCPlayEditor::~SPCPlayEditor()
{
    stopTimer();
}

void SPCPlayEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff2b2b2b));
    g.setColour(juce::Colours::white);
    g.setFont(16.0f);
    g.drawFittedText("SPCPlay - SHVC-SOUND Plugin",
                     getLocalBounds().removeFromTop(30),
                     juce::Justification::centred, 1);
}

void SPCPlayEditor::resized()
{
    auto area = getLocalBounds().reduced(10);
    area.removeFromTop(30);

    // COM ポート行
    {
        auto row = area.removeFromTop(26);
        labelPort.setBounds(row.removeFromLeft(70));
        comboPort.setBounds(row.removeFromLeft(90));
        row.removeFromLeft(4);
        btnRefresh.setBounds(row.removeFromLeft(55));
        row.removeFromLeft(4);
        btnConnect.setBounds(row.removeFromLeft(70));
        row.removeFromLeft(6);
        labelStatus.setBounds(row);
        area.removeFromTop(5);
    }

    // MIDI 行
    {
        auto row = area.removeFromTop(26);
        labelMidi.setBounds(row.removeFromLeft(70));
        comboMidi.setBounds(row.removeFromLeft(110));
        row.removeFromLeft(4);
        btnMidiRefresh.setBounds(row.removeFromLeft(55));
        row.removeFromLeft(4);
        btnMidiOpen.setBounds(row.removeFromLeft(60));
        row.removeFromLeft(6);
        labelMidiStatus.setBounds(row);
        area.removeFromTop(5);
    }

    // Driver SPC 行
    {
        auto row = area.removeFromTop(26);
        labelSpc.setBounds(row.removeFromLeft(80));
        btnBrowse.setBounds(row.removeFromRight(30));
        row.removeFromRight(4);
        btnInit.setBounds(row.removeFromRight(65));
        row.removeFromRight(4);
        editSpcPath.setBounds(row);
        area.removeFromTop(4);
    }

    // Instrument SPC 行
    {
        auto row = area.removeFromTop(26);
        labelGameSpc.setBounds(row.removeFromLeft(80));
        btnBrowseGame.setBounds(row.removeFromRight(30));
        row.removeFromRight(4);
        editGameSpcPath.setBounds(row);
        area.removeFromTop(4);
    }

    // 初期化状態行 (progress + ステータスラベル)
    {
        auto row = area.removeFromTop(22);
        progressBar.setBounds(row.removeFromLeft(120));
        area.removeFromTop(2);
    }
    {
        auto row = area.removeFromTop(52);
        labelInit.setBounds(row);
        area.removeFromTop(4);
    }

    // パラメータ行
    {
        auto r = area.removeFromTop(26);
        labelSrcn.setBounds(r.removeFromLeft(90));
        comboSrcn.setBounds(r);
        area.removeFromTop(4);
    }
    auto makeParamRow = [&](juce::Label& lbl, juce::Slider& sl) {
        auto r = area.removeFromTop(26);
        lbl.setBounds(r.removeFromLeft(90));
        sl.setBounds(r);
        area.removeFromTop(4);
    };
    makeParamRow(labelAdsr1, sliderAdsr1);
    makeParamRow(labelAdsr2, sliderAdsr2);

    // ログエリア
    area.removeFromTop(4);
    logArea.setBounds(area);
}

void SPCPlayEditor::timerCallback()
{
    // シリアル接続状態
    bool serialOk = processor.isSerialConnected();
    labelStatus.setText(serialOk ? "Connected" : "Disconnected", juce::dontSendNotification);
    labelStatus.setColour(juce::Label::textColourId,
                          serialOk ? juce::Colours::limegreen : juce::Colours::orangered);
    btnConnect.setButtonText(serialOk ? "Disconnect" : "Connect");

    // MIDI 接続状態
    bool midiOk = processor.isMidiDeviceOpen();
    labelMidiStatus.setText(midiOk ? "Open" : "Closed", juce::dontSendNotification);
    labelMidiStatus.setColour(juce::Label::textColourId,
                              midiOk ? juce::Colours::limegreen : juce::Colours::orangered);
    btnMidiOpen.setButtonText(midiOk ? "Close" : "Open");

    // 初期化状態
    bool initing = processor.isInitializing();
    progressVal = processor.getInitProgress();
    btnInit.setEnabled(!initing);

    auto status = processor.getInitStatus();
    labelInit.setText(status, juce::dontSendNotification);
    labelInit.setColour(juce::Label::textColourId,
                        (status == "Ready") ? juce::Colours::limegreen : juce::Colours::white);

    // ログ追記
    auto logs = processor.popLogs();
    if (!logs.isEmpty())
    {
        logArea.moveCaretToEnd();
        for (auto& line : logs)
            logArea.insertTextAtCaret(line + "\n");
    }
}

void SPCPlayEditor::refreshPortList()
{
    comboPort.clear();
    auto ports = SPCPlayProcessor::getAvailablePorts();
    for (int i = 0; i < ports.size(); i++)
        comboPort.addItem(ports[i], i + 1);
    if (ports.size() > 0)
        comboPort.setSelectedItemIndex(0);
}

void SPCPlayEditor::populateVoiceCombo(const juce::String& spcPath)
{
    voiceEntries.clear();
    comboSrcn.clear();

    juce::File f(spcPath);
    if (!f.existsAsFile())
    {
        for (int v = 0; v < 8; v++)
        {
            voiceEntries.add({ v, 0, 0xFF, 0xE0 });
            comboSrcn.addItem("V" + juce::String(v) + "  SRCN: $00", v + 1);
        }
        comboSrcn.setSelectedItemIndex(0);
        return;
    }

    juce::MemoryBlock data;
    f.loadFileAsData(data);
    if (data.getSize() < 0x10180) return;

    auto* bytes = reinterpret_cast<const uint8_t*>(data.getData());

    // Phase 1: DSP ボイス割り当て (キャプチャ時点で使用中)
    bool usedSrcn[256] = {};
    for (int v = 0; v < 8; v++)
    {
        int base = 0x10100 + v * 0x10;
        uint8_t srcn  = bytes[base + 0x04];
        uint8_t volL  = bytes[base + 0x00];
        uint8_t volR  = bytes[base + 0x01];
        uint8_t adsr1 = bytes[base + 0x05];
        uint8_t adsr2 = bytes[base + 0x06];

        if (srcn == 0 && volL == 0 && volR == 0) continue;

        usedSrcn[srcn] = true;
        voiceEntries.add({ v, srcn, adsr1, adsr2 });
        comboSrcn.addItem("V" + juce::String(v) + "  SRCN: $"
                          + juce::String::toHexString(srcn).toUpperCase().paddedLeft('0', 2),
                          voiceEntries.size());
    }

    // Phase 2: サンプルディレクトリのその他エントリ
    uint8_t dirPage = bytes[0x10100 + 0x5D];
    int dirBase = dirPage * 0x100;
    bool separatorAdded = false;

    for (int i = 0; i < 64; i++)
    {
        if (usedSrcn[i]) continue;

        int eOff = 0x100 + dirBase + i * 4;
        if (eOff + 1 >= static_cast<int>(data.getSize())) break;
        int startAddr = bytes[eOff] | (bytes[eOff + 1] << 8);
        if (startAddr < 0x0200 || startAddr > 0xEFFF) continue; // 空エントリはスキップ

        if (!separatorAdded) { comboSrcn.addSeparator(); separatorAdded = true; }

        voiceEntries.add({ -1, static_cast<uint8_t>(i), 0xFF, 0xE0 });
        comboSrcn.addItem("Other  SRCN: $"
                          + juce::String::toHexString(i).toUpperCase().paddedLeft('0', 2),
                          voiceEntries.size());
    }

    if (voiceEntries.isEmpty())
    {
        voiceEntries.add({ 0, 0, 0xFF, 0xE0 });
        comboSrcn.addItem("V0  SRCN: $00", 1);
    }

    comboSrcn.setSelectedItemIndex(0);
    const auto& first = voiceEntries[0];
    *processor.paramSrcn  = first.srcn;
    *processor.paramAdsr1 = first.adsr1;
    *processor.paramAdsr2 = first.adsr2;
    sliderAdsr1.setValue(first.adsr1, juce::dontSendNotification);
    sliderAdsr2.setValue(first.adsr2, juce::dontSendNotification);
}

void SPCPlayEditor::refreshMidiList()
{
    comboMidi.clear();
    midiDevices = juce::MidiInput::getAvailableDevices();
    for (int i = 0; i < midiDevices.size(); i++)
        comboMidi.addItem(midiDevices[i].name, i + 1);
    if (midiDevices.size() > 0)
        comboMidi.setSelectedItemIndex(0);
}
