#pragma once

#include "rokaj/dsp/ProcessorDsp.h"

#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>

class RokajAudioProcessor final : public juce::AudioProcessor
{
public:
    RokajAudioProcessor();
    ~RokajAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    [[nodiscard]] juce::AudioProcessorValueTreeState& getApvts() noexcept { return apvts_; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    [[nodiscard]] rokaj::dsp::ParameterValues readParametersFromHost() const noexcept;

    juce::AudioProcessorValueTreeState apvts_;
    rokaj::dsp::ProcessorDsp dsp_;

    std::atomic<float>* inputGainDbParam_ = nullptr;
    std::atomic<float>* driveParam_ = nullptr;
    std::atomic<float>* mixParam_ = nullptr;
    std::atomic<float>* outputGainDbParam_ = nullptr;
    std::atomic<float>* bypassRawParam_ = nullptr;
    juce::RangedAudioParameter* bypassParam_ = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RokajAudioProcessor)
};
