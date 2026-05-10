#include "PluginEditor.h"

SPCPlayEditor::SPCPlayEditor(SPCPlayProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setSize(420, 360);

    // COM ポートリスト
    addAndMakeVisible(labelPort);
    addAndMakeVisible(comboPort);
    refreshPortList();

    addAndMakeVisible(btnRefresh);
    btnRefresh.onClick = [this] { refreshPortList(); };

    addAndMakeVisible(btnConnect);
    btnConnect.onClick = [this]
    {
        if (processor.isSerialConnected())
        {
            processor.disconnectSerial();
        }
        else
        {
            auto port = comboPort.getText();
            if (port.isEmpty()) return;
            processor.connectSerial(port);
        }
    };

    addAndMakeVisible(labelStatus);
    labelStatus.setJustificationType(juce::Justification::centred);

    // MIDI デバイスリスト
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
            if (idx < 0 || idx >= midiDevices.size()) return;
            processor.openMidiDevice(midiDevices[idx].identifier);
        }
    };

    addAndMakeVisible(labelMidiStatus);
    labelMidiStatus.setJustificationType(juce::Justification::centred);

    // Sample # スライダー
    addAndMakeVisible(labelSrcn);
    addAndMakeVisible(sliderSrcn);
    sliderSrcn.setRange(0, 31, 1);
    sliderSrcn.setValue(*processor.paramSrcn);
    sliderSrcn.setSliderStyle(juce::Slider::LinearHorizontal);
    sliderSrcn.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 20);
    sliderSrcn.onValueChange = [this] {
        *processor.paramSrcn = static_cast<int>(sliderSrcn.getValue());
    };

    // ADSR1 スライダー
    addAndMakeVisible(labelAdsr1);
    addAndMakeVisible(sliderAdsr1);
    sliderAdsr1.setRange(0, 255, 1);
    sliderAdsr1.setValue(*processor.paramAdsr1);
    sliderAdsr1.setSliderStyle(juce::Slider::LinearHorizontal);
    sliderAdsr1.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 20);
    sliderAdsr1.onValueChange = [this] {
        *processor.paramAdsr1 = static_cast<int>(sliderAdsr1.getValue());
    };

    // ADSR2 スライダー
    addAndMakeVisible(labelAdsr2);
    addAndMakeVisible(sliderAdsr2);
    sliderAdsr2.setRange(0, 255, 1);
    sliderAdsr2.setValue(*processor.paramAdsr2);
    sliderAdsr2.setSliderStyle(juce::Slider::LinearHorizontal);
    sliderAdsr2.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 20);
    sliderAdsr2.onValueChange = [this] {
        *processor.paramAdsr2 = static_cast<int>(sliderAdsr2.getValue());
    };

    startTimer(1000);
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

    auto makeRow = [&](juce::Label& lbl, juce::ComboBox& cb,
                       juce::TextButton& btnR, juce::TextButton& btnA,
                       juce::Label& status)
    {
        auto row = area.removeFromTop(28);
        lbl.setBounds(row.removeFromLeft(70));
        cb.setBounds(row.removeFromLeft(100));
        row.removeFromLeft(4);
        btnR.setBounds(row.removeFromLeft(55));
        row.removeFromLeft(4);
        btnA.setBounds(row.removeFromLeft(70));
        row.removeFromLeft(4);
        status.setBounds(row);
        area.removeFromTop(6);
    };

    makeRow(labelPort, comboPort, btnRefresh,     btnConnect,  labelStatus);
    makeRow(labelMidi, comboMidi, btnMidiRefresh, btnMidiOpen, labelMidiStatus);

    area.removeFromTop(4);

    auto makeParamRow = [&](juce::Label& lbl, juce::Slider& sl) {
        auto r = area.removeFromTop(28);
        lbl.setBounds(r.removeFromLeft(90));
        sl.setBounds(r);
        area.removeFromTop(4);
    };

    makeParamRow(labelSrcn,  sliderSrcn);
    makeParamRow(labelAdsr1, sliderAdsr1);
    makeParamRow(labelAdsr2, sliderAdsr2);
}

void SPCPlayEditor::timerCallback()
{
    // シリアル接続状態
    bool serialOk = processor.isSerialConnected();
    labelStatus.setText(serialOk ? "Connected" : "Disconnected",
                        juce::dontSendNotification);
    labelStatus.setColour(juce::Label::textColourId,
                          serialOk ? juce::Colours::limegreen : juce::Colours::orangered);
    btnConnect.setButtonText(serialOk ? "Disconnect" : "Connect");

    // MIDI 接続状態
    bool midiOk = processor.isMidiDeviceOpen();
    labelMidiStatus.setText(midiOk ? "Open" : "Closed",
                            juce::dontSendNotification);
    labelMidiStatus.setColour(juce::Label::textColourId,
                              midiOk ? juce::Colours::limegreen : juce::Colours::orangered);
    btnMidiOpen.setButtonText(midiOk ? "Close" : "Open");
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
