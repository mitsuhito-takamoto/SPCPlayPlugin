#include "PluginEditor.h"

SPCPlayEditor::SPCPlayEditor(SPCPlayProcessor& p)
    : AudioProcessorEditor(&p), processor(p), progressBar(progressVal)
{
    setSize(460, 580);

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
    // デフォルトパス: exe から 4 階層上 (SPCPlay リポジトリルート) の spc700/custom_driver.spc
    {
        auto repoRoot = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                            .getParentDirectory()  // Standalone/
                            .getParentDirectory()  // Debug/
                            .getParentDirectory()  // artefacts/
                            .getParentDirectory()  // build/
                            .getParentDirectory(); // SPCPlayPlugin/
        // SPCPlayPlugin の親 = SPCPlay (リポジトリルート)
        auto spcFile = repoRoot.getParentDirectory().getChildFile("spc700/custom_driver.spc");
        editSpcPath.setText(spcFile.getFullPathName());
    }

    addAndMakeVisible(btnBrowse);
    btnBrowse.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser>("SPC ファイルを選択", juce::File{}, "*.spc");
        fileChooser->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc) {
                auto result = fc.getResult();
                if (result.existsAsFile())
                    editSpcPath.setText(result.getFullPathName());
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
        processor.startInit(editSpcPath.getText());
    };

    addAndMakeVisible(labelInit);
    labelInit.setMinimumHorizontalScale(1.0f);                     // 水平圧縮禁止 → 折り返しを促す
    labelInit.setJustificationType(juce::Justification::topLeft);  // 複数行は左上から
    addAndMakeVisible(progressBar);

    // --- パラメータ ---
    addAndMakeVisible(labelSrcn);
    addAndMakeVisible(sliderSrcn);
    sliderSrcn.setRange(0, 31, 1);
    sliderSrcn.setValue(*processor.paramSrcn);
    sliderSrcn.setSliderStyle(juce::Slider::LinearHorizontal);
    sliderSrcn.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 20);
    sliderSrcn.onValueChange = [this] { *processor.paramSrcn = (int)sliderSrcn.getValue(); };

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

    // SPC ファイル行
    {
        auto row = area.removeFromTop(26);
        labelSpc.setBounds(row.removeFromLeft(70));
        btnBrowse.setBounds(row.removeFromRight(30));
        row.removeFromRight(4);
        btnInit.setBounds(row.removeFromRight(65));
        row.removeFromRight(4);
        editSpcPath.setBounds(row);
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
    auto makeParamRow = [&](juce::Label& lbl, juce::Slider& sl) {
        auto r = area.removeFromTop(26);
        lbl.setBounds(r.removeFromLeft(90));
        sl.setBounds(r);
        area.removeFromTop(4);
    };
    makeParamRow(labelSrcn,  sliderSrcn);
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

void SPCPlayEditor::refreshMidiList()
{
    comboMidi.clear();
    midiDevices = juce::MidiInput::getAvailableDevices();
    for (int i = 0; i < midiDevices.size(); i++)
        comboMidi.addItem(midiDevices[i].name, i + 1);
    if (midiDevices.size() > 0)
        comboMidi.setSelectedItemIndex(0);
}
