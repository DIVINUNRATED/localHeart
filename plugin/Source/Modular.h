#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

// Synthé modulaire de localHeart : des modules (oscillateurs, filtre, enveloppe…) reliés
// par des câbles. Chaque câble transporte un signal échantillon par échantillon (avec un
// échantillon de retard, ce qui autorise les boucles de feedback comme sur un vrai rack).
namespace lh::mod
{
enum class Type : int { keys, vco, noise, lfo, env, vcf, vca, mixer, drive, delay, reverb, scope, output, count };

struct ParamDef
{
    const char* name;
    float min, max, def;
    bool log;
    const char* unit;
    int steps = 0;            // > 0 : sélecteur (ex. forme d'onde)
};

struct ModuleDef
{
    Type type;
    const char* id;
    const char* title;
    const char* subtitle;
    int width;
    std::vector<ParamDef> params;
    std::vector<const char*> ins, outs;
};

const std::vector<ModuleDef>& allDefs();
const ModuleDef& defOf (Type);
Type typeFromId (const juce::String&);

struct ModuleState
{
    juce::String id;
    Type type = Type::vco;
    float x = 0.0f, y = 0.0f;
    std::vector<float> params;
};

struct Cable
{
    juce::String from;  int fromPort = 0;   // sortie
    juce::String to;    int toPort = 0;     // entrée
    int colour = 0;
};

struct Patch
{
    bool active = true;
    std::vector<ModuleState> modules;
    std::vector<Cable> cables;

    juce::String toJson() const;
    static Patch fromJson (const juce::String&);
    static Patch makeDefault();
    /** Presets prêts à jouer : 0 Départ, 1 Basse, 2 Pad, 3 Lead, 4 Pluck */
    static Patch makePreset (int index);
    static juce::StringArray presetNames();
    juce::String presetName;
    ModuleState* find (const juce::String& id);
    const ModuleState* find (const juce::String& id) const;
    juce::String structureKey() const;      // change quand on ajoute/retire un module ou un câble
    ModuleState& add (Type, float x, float y);
};

//==============================================================================
class Engine
{
public:
    Engine();
    ~Engine();

    void prepare (double sampleRate);
    /** Thread message. Si seule la valeur des boutons change, le son continue sans coupure. */
    void setPatch (const Patch&);
    /** Thread audio : ajoute le son du patch dans L/R. */
    void render (float* left, float* right, int numSamples, const juce::MidiBuffer& midi);
    bool isActive() const;
    void allNotesOff();

    /** Dernières valeurs passées dans un module Scope (pour l'affichage). */
    void readScope (const juce::String& moduleId, float* dest, int count) const;
    /** Niveau de sortie récent (vumètre) */
    float getOutputLevel() const { return outLevel.load(); }

    struct Graph;

private:
    std::atomic<Graph*> current { nullptr };
    std::vector<std::unique_ptr<Graph>> keep;
    double sampleRate = 48000.0;
    std::atomic<float> outLevel { 0.0f };
};
} // namespace lh::mod
