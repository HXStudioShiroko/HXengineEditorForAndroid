#pragma once

#include "HXRender/Scene.h"

#include <string>
#include <vector>

namespace hx {

class SceneManager {
public:
    std::vector<Scene> Scenes;
    int ActiveIndex = 0;

    Scene& Current();
    const Scene& Current() const;

    bool SwitchTo(int index);
    void NextScene();
    int AddScene(const std::string& name);
    void RemoveScene(int index);

    void CreateEditorDemo();
    void CreateGameDefault();
    bool LoadOrCreate(bool editorMode);

    // Project-aware scene path. Empty root keeps the legacy executable-relative
    // Config/Scenes.hxscene behavior.
    void SetProjectRoot(const std::string& root) { m_projectRoot = root; }
    const std::string& ProjectRoot() const { return m_projectRoot; }

    bool LoadFromFile(const std::string& path);
    bool SaveToFile(const std::string& path) const;
    std::string DefaultScenePath() const;

    // Runtime: auto-advance and trigger checks. Returns the new scene index, or -1.
    int Update(float deltaSeconds, const Vec3& cameraPosition);
    int CheckTriggers(const Vec3& cameraPosition) const;
    void ResetRuntimeState();

    float ActiveTime() const { return m_activeTime; }

private:
    void OnSwitched();

    float m_activeTime = 0.0f;
    float m_triggerCooldown = 0.0f;
    std::string m_projectRoot;
};

} // namespace hx
