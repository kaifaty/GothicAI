#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/VectorImage>

class Renderer;
class InventoryMenu;
class CraftingMenu;
class ModPanelMenu;
class VideoWidget;

void drawGameFrame(Renderer& renderer, Tempest::Attachment& result,
                   Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId,
                   Tempest::VectorImage::Mesh& uiLayer, Tempest::VectorImage::Mesh& numOverlay,
                   InventoryMenu& inventory, CraftingMenu& crafting, ModPanelMenu& modPanel, VideoWidget& video);
