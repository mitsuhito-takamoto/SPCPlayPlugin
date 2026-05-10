#include "PluginEditor.h"

SPCPlayEditor::SPCPlayEditor(SPCPlayProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setSize(400, 300);

    // COM ポートリスト
    addAndMakeVisible(labelPort);
    addAndMakeVisible(comboPort);
    refreshPortList();

    // Refresh ボタン
    addAndMakeVisible(btnRefresh);
    btnRefresh.onClick = [this] { refreshPortList(); };

    // 接続ボタン
    addAndMakeVisible(btnConnect);
    btnConnect.onClick = [this]
    {
        if (processor.isSerialConnected())
        {
            processor.disconnectSerial();
            btnConnect.setButtonText("Connect");
        }
        else
        {
            auto port = comboPort.getText();
            if (port.isEmpty()) return;
            bool ok = processor.connectSerial(port);
            btnConnect.setButtonText(ok ? "Disconnect" : "Connect");
        }
    };

    // ステータスラベル
    addAndMakeVisible(labelStatus);
    labelStatus.setJustificationType(juce::Justification::centred);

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

    // 接続状態を 1 秒ごとに更新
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
    area.removeFromTop(30); // タイトル分

    // 接続行
    auto row = area.removeFromTop(28);
    labelPort.setBounds(row.removeFromLeft(80));
    comboPort.setBounds(row.removeFromLeft(100));
    row.removeFromLeft(4);
    btnRefresh.setBounds(row.removeFromLeft(60));
    row.removeFromLeft(4);
    btnConnect.setBounds(row.removeFromLeft(80));
    row.removeFromLeft(4);
    labelStatus.setBounds(row);

    area.removeFromTop(8);

    // パラメータ行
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
    bool connected = processor.isSerialConnected();
    labelStatus.setText(connected ? "Connected" : "Disconnected",
                        juce::dontSendNotification);
    labelStatus.setColour(juce::Label::textColourId,
                          connected ? juce::Colours::limegreen : juce::Colours::orangered);
    btnConnect.setButtonText(connected ? "Disconnect" : "Connect");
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
