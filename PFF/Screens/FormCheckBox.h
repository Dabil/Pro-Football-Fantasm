#pragma once
#include "UI/Widgets/Button.h"
#include "Input/Event.h"
#include "Utilities/Text/TextClip.h"
#include <functional>

// PFF form checkbox: uses the established Button focus/pointer behavior.
// Brackets are intentional checkbox text, never added to other buttons.
class FormCheckBox final : public Button
{
  public:
    explicit FormCheckBox(std::string caption) : m_caption(std::move(caption))
    {
        setChecked(false);
        setActivationCallback([this](const ButtonActivationResult& r) {
            if (!r.activated)
                return;
            setChecked(!m_checked);
            const auto changed = m_changed;
            if (changed)
                changed(m_checked);
        });
    }
    bool checked() const
    {
        return m_checked;
    }
    void setChecked(bool checked)
    {
        m_checked = checked;
        refreshLabel();
    }
    void setLeftAlignedWidth(int width)
    {
        if (m_leftAlignedWidth == width)
            return;
        m_leftAlignedWidth = width;
        refreshLabel();
    }
    void setChangeCallback(std::function<void(bool)> changed)
    {
        m_changed = std::move(changed);
    }
    bool handleEvent(const Input::Event& event) override
    {
        if (const auto* key = event.asKey())
            if (isEnabled() && isVisible() && isFocused() && key->pressed && !key->modifiers.ctrl &&
                !key->modifiers.alt && (key->code == Input::KeyCode::Space || key->character == U' '))
            {
                activate();
                return true;
            }
        return Button::handleEvent(event);
    }

  private:
    void refreshLabel()
    {
        std::string text = std::string(m_checked ? "[x] " : "[ ] ") + m_caption;
        if (m_leftAlignedWidth > 0)
        {
            text = TextClip::clipUtf8Text(text, m_leftAlignedWidth);
            const int width = TextClip::measureDisplayWidth(UnicodeConversion::utf8ToU32(text));
            text.append(static_cast<std::size_t>(std::max(0, m_leftAlignedWidth - width)), ' ');
        }
        setLabel(text);
    }

    std::string m_caption;
    int m_leftAlignedWidth = 0;
    bool m_checked = false;
    std::function<void(bool)> m_changed;
};
