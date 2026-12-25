// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "section_passes.h"

#include "emissive.h"
#include "equipment.h"
#include "grass.h"
#ifdef R5VK_PLANTED
#include "planted.h"
#endif
#include "textures.h"
#include "wallmarks.h"

namespace gamevk
{
SectionPasses::SectionPasses(VkPhysicalDevice physical, VkDevice device) : physical_(physical), device_(device) {}
SectionPasses::~SectionPasses() = default;

uint32_t SectionPasses::meadow(VkCommandBuffer command, const FrameSections& sections, const float* view,
    const float* projection, const float* viewProjection, const Textures& levelTextures, const SectionViews& views, uint32_t* lodDraws)
{
    if (!grass_)
        grass_ = std::make_unique<GrassPass>(physical_, device_, sections.mipBias);
    const Target id(views.id, VK_FORMAT_R32_UINT, views.extent);
    const Target albedo(views.albedo, VK_FORMAT_R8G8B8A8_UNORM, views.extent);
    const Target position(views.position, VK_FORMAT_R16G16B16A16_SFLOAT, views.extent);
    const Target depth(views.depth, VK_FORMAT_D32_SFLOAT, views.extent);
    GrassInputs in;
    in.meadow = sections.meadow;
    in.wind = sections.wind;
    in.view = view;
    in.projection = projection;
    in.viewProjection = viewProjection;
    in.meshes = sections.meshes;
    in.meshCount = sections.meshCount;
    in.levelTextures = &levelTextures;
    in.frameImages = sections.frameImages;
    in.sampler = levelTextures.sampler();
    return grass_->record(command, in, {&id, &albedo, &position, &depth}, VK_ATTACHMENT_LOAD_OP_LOAD, lodDraws);
}

uint32_t SectionPasses::equipment(VkCommandBuffer command, const FrameSections& sections, const float* view,
    const float* handsProjection, const Textures& levelTextures, const SectionViews& views)
{
    if (!equipment_)
        equipment_ = std::make_unique<EquipmentPass>(physical_, device_, levelTextures.sampler());
    const Target id(views.id, VK_FORMAT_R32_UINT, views.extent);
    const Target albedo(views.albedo, VK_FORMAT_R8G8B8A8_UNORM, views.extent);
    const Target position(views.position, VK_FORMAT_R16G16B16A16_SFLOAT, views.extent);
    const Target depth(views.depth, VK_FORMAT_D32_SFLOAT, views.extent);
    EquipmentInputs in;
    in.equipment = sections.equipment;
    in.generation = sections.sceneGeneration;
    in.handsProjection = handsProjection;
    in.view = view;
    in.images = sections.images;
    in.imageCount = sections.imageCount;
    return equipment_->record(command, in, id, albedo, position, depth);
}

uint32_t SectionPasses::wallmarks(VkCommandBuffer command, const FrameSections& sections, const LevelGpu& level,
    const Textures& levelTextures, const SectionViews& views)
{
    if (!wallmarks_)
        wallmarks_ = std::make_unique<WallmarkPass>(physical_, device_, sections.mipBias);
    const Target albedo(views.albedo, VK_FORMAT_R8G8B8A8_UNORM, views.extent);
    const Target depth(views.depth, VK_FORMAT_D32_SFLOAT, views.extent);
    WallmarkInputs in;
    in.wallmarks = sections.wallmarks;
    in.level = &level;
    in.levelTextures = &levelTextures;
    in.objectId = views.id;
    in.frameImages = sections.frameImages;
    return wallmarks_->record(command, in, albedo, depth);
}

uint32_t SectionPasses::emissive(VkCommandBuffer command, const FrameSections& sections, const float* viewProjection,
    const Textures& levelTextures, const Target& accum, VkImageView depth)
{
    if (!emissive_)
        emissive_ = std::make_unique<EmissivePass>(physical_, device_);
    EmissivePass* pass = emissive_.get();
#ifdef R5VK_PLANTED
    if (planted::fault() == planted::Fault::EmissiveAdded)
    {
        if (!addedEmissive_)
            addedEmissive_ =
                std::make_unique<EmissivePass>(physical_, device_, VK_FORMAT_R16G16B16A16_SFLOAT, true);
        pass = addedEmissive_.get();
    }
#endif
    EmissiveInputs in;
    in.emissive = sections.emissive;
    in.viewProjection = viewProjection;
    in.hudViewProjection = sections.handsProjection;
    in.meshes = sections.meshes;
    in.meshCount = sections.meshCount;
    in.frameImages = sections.frameImages;
    in.sampler = levelTextures.sampler();
    return pass->record(command, in, accum, depth);
}
}
