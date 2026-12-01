#include "app/Application.h"

#include "app/ColorModel.h"
#include "app/Tools.h"

#include <format>

namespace app
{

// 提示气泡域：文案生成（纯查表 + 少量状态）、悬停计时与绘制。
// 文案只依赖控件 id 与当前状态，不参与命中，因此可以和命中判定分开维护。
std::wstring Application::TooltipText(ui::WidgetId id) const
{
    if (const int index = m_appUi.documentTabs.TabIndex(id); index >= 0)
    {
        return std::format(L"切换到文档：{}", DocumentAt(index).Name());
    }
    if (const int index = m_appUi.documentTabs.CloseIndex(id); index >= 0)
    {
        return std::format(L"关闭文档：{}", DocumentAt(index).Name());
    }
    if (id >= ui::kMenuButtonBase && id < ui::kMenuButtonBase + app::kMenuCount)
    {
        return app::kMenuTitles[id - ui::kMenuButtonBase];
    }
    if (id >= app::widget::kToolbarBase && !m_appUi.toolbarItems.empty() &&
        id < app::widget::kToolbarBase + m_appUi.toolbarItems.size())
    {
        const ui::ToolbarItem& item = m_appUi.toolbarItems[id - app::widget::kToolbarBase];
        return item.separator ? std::wstring{} : item.tooltip;
    }
    if (id >= app::widget::kToolBase && id < app::widget::kToolBase + app::kToolCount)
    {
        static constexpr Command kToolCommands[app::kToolCount] = {
            Command::ToolBrush,
            Command::ToolEraser,
            Command::ToolSelect,
            Command::ToolLasso,
            Command::ToolEyedropper,
            Command::ToolTransform,
            Command::ToolGradient,
            Command::ToolText,
            Command::ToolMagicWand,
            Command::ToolBucket,
            Command::ToolLine,
            Command::ToolRect,
            Command::ToolEllipse,
            Command::ToolCurve,
            Command::ToolShapeEdit,
            Command::ToolPolyline,
        };
        const size_t index = id - app::widget::kToolBase;
        const std::wstring key = ShortcutText(static_cast<int>(kToolCommands[index]));
        const std::wstring name = app::kToolTitles[index];
        return key.empty() ? name : std::format(L"{} ({})", name, key);
    }
    if (const int layerIndex = LayerIndexFromWidget(id); layerIndex >= 0)
    {
        return m_document.Layers()[static_cast<size_t>(layerIndex)].name;
    }
    if (const int actionIndex = LayerRowActionIndex(id); actionIndex >= 0)
    {
        const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(actionIndex)];
        const bool lock = id >= ui::ListView::kRowLockBase;
        const std::wstring action = lock ? (layer.locked ? L"解锁" : L"锁定")
                                         : (layer.visible ? L"隐藏" : L"显示");
        return std::format(L"{}：{}", action, layer.name);
    }
    if (id >= app::widget::kPaletteBase &&
        id < app::widget::kPaletteBase + static_cast<ui::WidgetId>(ui::kPaletteCapacity))
    {
        return L"应用色板颜色（右键移除）";
    }

    // 不随状态变化的提示集中成表；带快捷键、展开状态或窗口状态的提示仍显式生成。
    struct StaticTooltip
    {
        ui::WidgetId id;
        const wchar_t* text;
    };
    static constexpr StaticTooltip kStaticTooltips[] = {
        { app::widget::kSliderBase + 1, L"不透明度" },
        { app::widget::kSliderBase + 2, L"硬度" },
        { app::widget::kSliderBase + 3, L"笔压对大小的影响" },
        { app::widget::kSliderBase + 4, L"笔压对不透明度的影响" },
        { app::widget::kSliderBase + 5, L"笔压曲线（小于 1 更敏感，大于 1 更迟缓）" },
        { app::widget::kSliderBase + 6, L"抖动修正" },
        { app::widget::kSliderBase + 7, L"笔尖纤维纹理强度" },
        { app::widget::kSliderBase + 8, L"纸纹强度" },
        { app::widget::kSliderBase + 9, L"混色：画笔色向画布颜色靠拢的比例" },
        { app::widget::kSliderBase + 10, L"稀释：压低这一笔的不透明度" },
        { app::widget::kSliderBase + 11, L"色延伸：起笔颜色沿笔迹保留的程度" },
        { app::widget::kSliderBase + 12, L"容差：魔棒与油漆桶匹配颜色的范围" },
        { app::widget::kCheckGrid, L"显示网格" },
        { app::widget::kComboBlend, L"图层混合模式" },
        { app::widget::kSliderLayerOpacity, L"图层不透明度" },
        { app::widget::kSliderShapeSize, L"选中形状的描边粗细" },
        { app::widget::kSliderShapeSmooth, L"曲线的折线化平滑度" },
        { app::widget::kSliderShapeCorner, L"矩形与折线的圆角半径" },
        { app::widget::kSliderShapeThickness,
          L"2D 挤出厚度：路径两侧各挤出该距离，闭合形状内部填实" },
        { app::widget::kSliderCurveSmooth, L"新建曲线的折线化平滑度" },
        { app::widget::kShapeColorRow, L"把前景色应用到选中形状" },
        { app::widget::kSliderTextSize, L"字号（画布像素）" },
        { app::widget::kTextFontRow, L"字体（点按切换下一款）" },
        { app::widget::kTextAlignRow, L"对齐（点按切换）" },
        { app::widget::kCheckTextBold, L"粗体" },
        { app::widget::kCheckTextItalic, L"斜体" },
        { app::widget::kCheckGradientRadial, L"径向渐变" },
        { app::widget::kColorSwatch, L"前景色（点按取色）" },
        { app::widget::kColorSecondary, L"背景色（点按取色）" },
        { app::widget::kColorWheelRing, L"色轮：拖动选色相" },
        { app::widget::kColorWheelSquare, L"色轮：横向饱和度，纵向明度" },
        { app::widget::kColorBarBase, L"色相" },
        { app::widget::kColorBarBase + 1, L"饱和度" },
        { app::widget::kColorBarBase + 2, L"明度" },
        { app::widget::kColorBarBase + 3, L"不透明度" },
        { app::widget::kColorScroll, L"滚动颜色视图" },
        { app::widget::kPaletteAdd, L"把当前颜色加入色板" },
        { app::widget::kLayerScroll, L"滚动图层列表" },
        { app::widget::kPropertiesScroll, L"滚动属性" },
        { app::widget::kLayerGroup, L"新建组" },
        { app::widget::kLayerAdd, L"新建图层" },
        { app::widget::kLayerNewVector, L"新建矢量图层" },
        { app::widget::kLayerRemove, L"删除图层" },
        { ui::kWindowMinimize, L"最小化" },
        { ui::kWindowClose, L"关闭" },
    };
    for (const StaticTooltip& entry : kStaticTooltips)
    {
        if (entry.id == id)
        {
            return entry.text;
        }
    }

    switch (id)
    {
    case app::widget::kSliderBase:
    {
        // 提示里带上当前绑定：改绑之后这里跟着变，不会说错话。
        const std::wstring smaller = ShortcutText(static_cast<int>(Command::BrushSizeDecrease));
        const std::wstring larger = ShortcutText(static_cast<int>(Command::BrushSizeIncrease));
        if (!smaller.empty() && !larger.empty())
        {
            return std::format(L"笔刷大小（{} / {}）", smaller, larger);
        }
        return L"笔刷大小";
    }
    case app::widget::kSectionBrush:
    {
        const wchar_t* name = app::ToolSectionTitleForTool(m_state.activeTool);
        return m_state.brushSectionExpanded ? std::format(L"折叠{}", name)
                                            : std::format(L"展开{}", name);
    }
    case app::widget::kSectionLayer:
        return m_state.layerSectionExpanded ? L"折叠图层" : L"展开图层";
    case app::widget::kSectionGradient:
        return m_state.gradientSectionExpanded ? L"折叠渐变" : L"展开渐变";
    case app::widget::kSectionText:
        return m_state.textSectionExpanded ? L"折叠文字" : L"展开文字";
    case app::widget::kSectionShape:
        return m_state.shapeSectionExpanded ? L"折叠形状" : L"展开形状";
    case app::widget::kColorSwap:
        return std::format(L"交换前景/背景色（{}）",
                           ShortcutText(static_cast<int>(Command::SwapColors)));
    case app::widget::kColorViewWheel:
        return m_state.colorViewWheel ? L"隐藏色轮" : L"显示色轮";
    case app::widget::kColorViewHsv:
        return m_state.colorViewHsv ? L"隐藏颜色滑块" : L"显示颜色滑块";
    case app::widget::kColorViewPalette:
        return m_state.colorViewPalette ? L"隐藏色板" : L"显示色板";
    case ui::kWindowMaximize:
        return m_windowHost->Maximized() ? L"还原" : L"最大化";
    default:
        return {};
    }
}

bool Application::TooltipSuppressed() const
{
    return m_appUi.popups.SuppressesTooltip();
}

void Application::UpdateTooltip(ui::WidgetId id)
{
    m_appUi.tooltip.Update(id, static_cast<float>(m_cursorX), static_cast<float>(m_cursorY));
}

void Application::ResetTooltip()
{
    m_appUi.tooltip.Reset();
}

void Application::DrawTooltip()
{
    m_appUi.tooltip.Draw(m_uiHost.Renderer(), m_uiHost.Text(), m_uiHost.ThemeRef(), m_windowHost->ClientBounds(), m_uiHost.DpiScale(),
                   TooltipSuppressed());
}

} // namespace app
