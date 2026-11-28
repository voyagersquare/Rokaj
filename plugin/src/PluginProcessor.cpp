#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cstddef>
#include <memory>
#include <span>
#include <string>

namespace
{
std::unique_ptr<juce::AudioParameterFloat> makeFloatParam(const rokaj::dsp::FloatParameterSpec& spec)
{
    const auto range = juce::NormalisableRange<float>(spec.minValue, spec.maxValue, spec.step);
    auto attributes = juce::AudioParameterFloatAttributes().withLabel(std::string(spec.unit));

    return std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { std::string(spec.id), 1 },
        std::string(spec.name),
        range,
        spec.defaultValue,
        attributes);
}

std::unique_ptr<juce::AudioParameterBool> makeBoolParam(const rokaj::dsp::BoolParameterSpec& spec)
{
    return std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { std::string(spec.id), 1 },
        std::string(spec.name),
        spec.defaultValue);
}
} // namespace

RokajAudioProcessor::RokajAudioProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    , apvts_(*this, nullptr, "RokajParameters", createParameterLayout())
{
    using namespace rokaj::dsp::params;

    inputGainDbParam_ = apvts_.getRawParameterValue(std::string(kInputGainDb.id));
    driveParam_ = apvts_.getRawParameterValue(std::string(kDrive.id));
    mixParam_ = apvts_.getRawParameterValue(std::string(kMix.id));
    outputGainDbParam_ = apvts_.getRawParameterValue(std::string(kOutputGainDb.id));
    bypassRawParam_ = apvts_.getRawParameterValue(std::string(kBypass.id));
    bypassParam_ = apvts_.getParameter(std::string(kBypass.id));
}

juce::AudioProcessorValueTreeState::ParameterLayout RokajAudioProcessor::createParameterLayout()
{
    using namespace rokaj::dsp::params;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(makeFloatParam(kInputGainDb));
    layout.add(makeFloatParam(kDrive));
    layout.add(makeFloatParam(kMix));
    layout.add(makeFloatParam(kOutputGainDb));
    layout.add(makeBoolParam(kBypass));
    return layout;
}

const juce::String RokajAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool RokajAudioProcessor::acceptsMidi() const { return false; }
bool RokajAudioProcessor::producesMidi() const { return false; }
bool RokajAudioProcessor::isMidiEffect() const { return false; }
double RokajAudioProcessor::getTailLengthSeconds() const { return 0.0; }

int RokajAudioProcessor::getNumPrograms() { return 1; }
int RokajAudioProcessor::getCurrentProgram() { return 0; }
void RokajAudioProcessor::setCurrentProgram(int) {}
const juce::String RokajAudioProcessor::getProgramName(int) { return {}; }
void RokajAudioProcessor::changeProgramName(int, const juce::String&) {}

void RokajAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    rokaj::dsp::ProcessSpec spec {
        .sampleRate = sampleRate,
        .maxBlockSize = samplesPerBlock > 0 ? static_cast<std::size_t>(samplesPerBlock) : 512U,
        .numChannels = static_cast<std::size_t>(juce::jmax(1, getTotalNumOutputChannels()))
    };

    dsp_.prepare(spec);
    dsp_.snapParameters(readParametersFromHost());
}

void RokajAudioProcessor::releaseResources()
{
    dsp_.reset();
}

bool RokajAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& outputSet = layouts.getMainOutputChannelSet();
    if (outputSet != juce::AudioChannelSet::mono() && outputSet != juce::AudioChannelSet::stereo())
        return false;

    return outputSet == layouts.getMainInputChannelSet();
}

void RokajAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const auto totalNumInputChannels = getTotalNumInputChannels();
    const auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto ch = totalNumInputChannels; ch < totalNumOutputChannels; ++ch)
        buffer.clear(ch, 0, buffer.getNumSamples());

    const auto numChannels = static_cast<std::size_t>(buffer.getNumChannels());
    const auto numSamples = static_cast<std::size_t>(buffer.getNumSamples());

    dsp_.setParameters(readParametersFromHost());
    dsp_.process(std::span<float* const>(buffer.getArrayOfWritePointers(), numChannels), numSamples);
}

bool RokajAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* RokajAudioProcessor::createEditor()
{
    return new RokajAudioProcessorEditor(*this);
}

void RokajAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    const auto state = apvts_.copyState();
    if (const auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void RokajAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (const auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        if (xml->hasTagName(apvts_.state.getType()))
            apvts_.replaceState(juce::ValueTree::fromXml(*xml));
    }
}

juce::AudioProcessorParameter* RokajAudioProcessor::getBypassParameter() const
{
    return bypassParam_;
}

rokaj::dsp::ParameterValues RokajAudioProcessor::readParametersFromHost() const noexcept
{
    rokaj::dsp::ParameterValues values {};

    if (inputGainDbParam_ != nullptr)
        values.inputGainDb = inputGainDbParam_->load(std::memory_order_relaxed);
    if (driveParam_ != nullptr)
        values.drive = driveParam_->load(std::memory_order_relaxed);
    if (mixParam_ != nullptr)
        values.mix = mixParam_->load(std::memory_order_relaxed);
    if (outputGainDbParam_ != nullptr)
        values.outputGainDb = outputGainDbParam_->load(std::memory_order_relaxed);
    if (bypassRawParam_ != nullptr)
        values.bypass = bypassRawParam_->load(std::memory_order_relaxed) >= 0.5f;

    return values;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RokajAudioProcessor();
}
