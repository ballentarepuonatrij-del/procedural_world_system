#pragma once
#include "planet/preferences.hpp"
#include <windows.h>
#include <functional>
#include <vector>

namespace planet {
std::filesystem::path defaultPreferencesPath();
enum class SettingsResult {Cancelled,Applied,Loaded,Experiment};
struct SlotInfo {std::wstring description;bool available=false;};
SlotInfo describeSlot(const std::filesystem::path& directory,unsigned slot);
struct ExperimentButton {
    std::wstring group,label;
    std::function<void()> run;
};
struct SettingsActions {
    std::function<void(const Preferences&,double)> commit;
    std::function<void(const Preferences&)> preview;
    std::function<SlotInfo(unsigned)> slot;
    std::function<void(unsigned)> save,load;
    std::vector<ExperimentButton> experiments;
    std::function<void()> resetExperiments;
    std::function<double(const Modules&)> maximumTimeScale;
    double timeScale=1;
};
SettingsResult settingsDialog(HWND owner,const Preferences& initial,const SettingsActions& actions);
enum class MainChoice {Create,Load,Exit};
MainChoice mainMenu(std::uint64_t seed,const std::function<void(std::uint64_t)>& remember,
                    const std::filesystem::path& saves,const std::function<void(unsigned)>& load);
enum class PauseChoice {Resume,Settings,Main};
PauseChoice pauseMenu(HWND owner);
} // namespace planet
