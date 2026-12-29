#include <common/spine_loader.h>

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <dmsdk/dlib/hash.h>
#include <dmsdk/dlib/log.h>
#include <dmsdk/gamesys/resources/res_textureset.h>

#include <spine/Bone.h>
#include <spine/BoundingBoxAttachment.h>
#include <spine/ClippingAttachment.h>
#include <spine/Extension.h>
#include <spine/MeshAttachment.h>
#include <spine/PathAttachment.h>
#include <spine/PointAttachment.h>
#include <spine/RegionAttachment.h>
#include <spine/Sequence.h>
#include <spine/Skeleton.h>
#include <spine/SkeletonBinary.h>
#include <spine/SkeletonData.h>
#include <spine/SkeletonJson.h>
#include <spine/Skin.h>
#include <spine/Slot.h>

#if 0
#define DEBUGLOG(...) dmLogWarning("DEBUG: " __VA_ARGS__)
#else
#define DEBUGLOG(...)
#endif

namespace dmSpine
{
    struct SkeletonStorage
    {
        template <typename T>
        struct Block
        {
            unsigned char* m_Data;
            size_t         m_Remaining;
            size_t         m_Used;

            void* Take(size_t size);
            bool Matches(spine::Array<T*>& objects) const
            {
                if (!m_Data)
                {
                    return true;
                }

                if (m_Remaining || objects.size() != m_Used / sizeof(T))
                {
                    return false;
                }

                for (size_t i = 0; i < objects.size(); ++i)
                {
                    if ((void*)objects[i] != m_Data + i * sizeof(T))
                    {
                        return false;
                    }
                }

                return true;
            }

            bool Contains(const void* ptr) const
            {
                return (uintptr_t)ptr - (uintptr_t)m_Data < m_Used;
            }

        };

        Block<spine::Bone> m_Bones;
        Block<spine::Slot> m_Slots;
    };

    // Each array lives exactly as long as its skeleton. Keep them separate:
    // a combined allocation crosses the large-allocation threshold on macOS
    // even for Spineboy. Deforms, child arrays and tracks grow independently.
    template <typename T>
    void* SkeletonStorage::Block<T>::Take(size_t size)
    {
        if (size != sizeof(T) || !m_Remaining)
        {
            return 0;
        }

        // calloc provides the base alignment. sizeof(T) already includes the
        // padding needed to align every element of an array of T.
        static_assert(alignof(T) <= alignof(max_align_t), "Spine storage needs an aligned allocator");
        if (!m_Data)
        {
            if (m_Remaining <= SIZE_MAX / sizeof(T))
            {
                m_Data = (unsigned char*)calloc(m_Remaining, sizeof(T));
            }

            if (!m_Data)
            {
                m_Remaining = 0;
                return 0;
            }
        }

        unsigned char* ptr = m_Data + m_Used;
        m_Used += sizeof(T);
        --m_Remaining;
        return ptr;
    }

    // The runtime has one allocator for all scenes and threads. Restrict
    // packing to the construction of one model, and suppress individual
    // frees only while that same model is being destroyed.
    struct SkeletonStorageScope;
    static thread_local SkeletonStorageScope* g_SkeletonScope = 0;

    struct SkeletonStorageScope
    {
        SkeletonStorageScope* m_Previous;
        SkeletonStorage*      m_Storage;
        const char*           m_Source;

        explicit SkeletonStorageScope(SkeletonStorage* storage)
        : m_Previous(g_SkeletonScope), m_Storage(storage), m_Source(0)
        {
            g_SkeletonScope = this;
        }

        ~SkeletonStorageScope()
        {
            g_SkeletonScope = m_Previous;
        }

        // Spine 4.3 tags Bone and Slot new expressions with their source.
        // Never pack another allocation by size alone. For example, an Array
        // of 35 pointers is also 280 bytes and may be reallocated later.
        bool IsSkeletonSource(const char* file)
        {
            if (!file)
            {
                return false;
            }

            if (file == m_Source)
            {
                return true;
            }

            const char* name = file;
            for (const char* p = file; *p; ++p)
            {
                if (*p == '/' || *p == '\\')
                {
                    name = p + 1;
                }
            }

            if (strcmp(name, "Skeleton.cpp") != 0)
            {
                return false;
            }

            m_Source = file;
            return true;
        }

    };

    struct ModelExtension : spine::DefaultSpineExtension
    {
        void* _calloc(size_t size, const char* file, int line) override
        {
            SkeletonStorageScope* scope = g_SkeletonScope;
            if (scope && scope->m_Storage && (size == sizeof(spine::Bone) || size == sizeof(spine::Slot)) && scope->IsSkeletonSource(file))
            {
                // Both types can have the same size. Skeleton constructs the
                // bones first, followed by the slots. Each has a fixed count.
                if (void* ptr = scope->m_Storage->m_Bones.Take(size))
                {
                    return ptr;
                }

                if (void* ptr = scope->m_Storage->m_Slots.Take(size))
                {
                    return ptr;
                }
            }

            return DefaultSpineExtension::_calloc(size, file, line);
        }

        void _free(void* ptr, const char* file, int line) override
        {
            SkeletonStorage* storage = g_SkeletonScope ? g_SkeletonScope->m_Storage : 0;
            if (storage && (storage->m_Bones.Contains(ptr) || storage->m_Slots.Contains(ptr)))
            {
                return;
            }

            DefaultSpineExtension::_free(ptr, file, line);
        }

    };

    spine::Skeleton* NewModelSkeleton(spine::SkeletonData& data, SkeletonStorage*& storage)
    {
        // Pooling needs one descriptor and one block per nonempty group.
        // Keep ordinary allocation when the descriptor cancels the savings.
        const size_t bones = data.getBones().size();
        const size_t slots = data.getSlots().size();
        const size_t pooled_allocations = 1 + (bones != 0) + (slots != 0);
        storage = bones + slots > pooled_allocations ? (SkeletonStorage*)calloc(1, sizeof(SkeletonStorage)) : 0;
        if (storage)
        {
            storage->m_Bones.m_Remaining = bones;
            storage->m_Slots.m_Remaining = slots;
        }

        spine::Skeleton* skeleton;
        {
            SkeletonStorageScope scope(storage);
            skeleton = new spine::Skeleton(data);
        }
        if (storage && !storage->m_Bones.m_Data && !storage->m_Slots.m_Data)
        {
            // The runtime used its ordinary allocator for the entire skeleton.
            free(storage);
            storage = 0;
        }
        if (storage)
        {
            // If allocation sites change in a future runtime, do not keep
            // storage for anything other than the skeleton-owned objects.
            if (!storage->m_Bones.Matches(skeleton->getBones()) || !storage->m_Slots.Matches(skeleton->getSlots()))
            {
                DeleteSkeleton(skeleton, storage);
                storage = 0;
                return new spine::Skeleton(data);
            }
        }
        return skeleton;
    }

    void DeleteSkeleton(spine::Skeleton* skeleton, SkeletonStorage* storage)
    {
        {
            SkeletonStorageScope scope(storage);
            delete skeleton; // Run all destructors before returning the blocks.
        }
        if (storage)
        {
            free(storage->m_Bones.m_Data);
            free(storage->m_Slots.m_Data);
            free(storage);
        }
    }
}

namespace spine
{
    SpineExtension* getDefaultExtension()
    {
        return new dmSpine::ModelExtension();
    }
}

namespace dmSpine
{
    static int SignedTextureExtent(float packed_extent, float uv_extent)
    {
        if (fabsf(uv_extent) < 1.0e-7f)
        {
            return 1;
        }
        int extent = (int) roundf(packed_extent / uv_extent);
        return extent == 0 ? (uv_extent < 0.0f ? -1 : 1) : extent;
    }

    static spine::AtlasRegion* CreateRegionsFromQuads(dmGameSystemDDF::TextureSet* texture_set_ddf)
    {
        const float* tex_coords = (const float*) texture_set_ddf->m_TexCoords.m_Data;
        uint32_t animation_count = texture_set_ddf->m_Animations.m_Count;
        dmGameSystemDDF::TextureSetAnimation* animations = texture_set_ddf->m_Animations.m_Data;

        spine::AtlasRegion* regions = new spine::AtlasRegion[animation_count];
        for (uint32_t i = 0; i < animation_count; ++i)
        {
            dmGameSystemDDF::TextureSetAnimation* animation = &animations[i];
            uint32_t frame_index = animation->m_Start;
            const float* tc = &tex_coords[frame_index * 4 * 2];

            // Texture-set quads are either
            // [(minU,maxV),(minU,minV),(maxU,minV),(maxU,maxV)] or, when
            // packed rotated, [(minU,maxV),(maxU,maxV),(maxU,minV),(minU,minV)].
            bool unrotated = tc[1] == tc[7];
            float min_u;
            float min_v;
            float max_u;
            float max_v;

            spine::AtlasRegion& region = regions[i];
            if (unrotated)
            {
                min_u = tc[0];
                min_v = tc[1];
                max_u = tc[4];
                max_v = tc[5];

                region.setU(min_u);
                region.setV(max_v);
                region.setU2(max_u);
                region.setV2(min_v);
            }
            else
            {
                min_u = tc[6];
                min_v = tc[7];
                max_u = tc[2];
                max_v = tc[3];

                region.setU(max_u);
                region.setV(min_v);
                region.setU2(min_u);
                region.setV2(max_v);
            }

            region.setName(animation->m_Id);
            region.setIndex((int) i);
            region.setDegrees(unrotated ? 0 : 90);
            region.setRotate(!unrotated);
            region.setOffsetX(0.0f);
            region.setOffsetY(0.0f);
            region.setOriginalWidth((int) animation->m_Width);
            region.setOriginalHeight((int) animation->m_Height);
            region.setPackedWidth(unrotated ? (int) animation->m_Width : (int) animation->m_Height);
            region.setPackedHeight(unrotated ? (int) animation->m_Height : (int) animation->m_Width);
            region.setRegionWidth(unrotated ? (int) animation->m_Width : (int) animation->m_Height);
            region.setRegionHeight(unrotated ? (int) animation->m_Height : (int) animation->m_Width);
            // SkeletonRenderer batches by texture identity. Regions on a single
            // texture can share a stable key even when their UVs are rotated.
            region.setRendererObject(texture_set_ddf->m_PageCount <= 1 ? regions : &region);

            DEBUGLOG("region %u '%s': uv=(%.3f, %.3f)-(%.3f, %.3f), rotated=%d",
                     i, animation->m_Id, region.getU(), region.getV(), region.getU2(), region.getV2(), !unrotated);
        }
        return regions;
    }

    spine::AtlasRegion* CreateRegions(dmGameSystemDDF::TextureSet* texture_set_ddf)
    {
        if (!texture_set_ddf)
        {
            return 0;
        }
        return CreateRegionsFromQuads(texture_set_ddf);
    }

    DefoldAtlasAttachmentLoader::DefoldAtlasAttachmentLoader(dmGameSystemDDF::TextureSet* texture_set_ddf,
                                                               spine::AtlasRegion* regions)
    : m_Regions(0)
    , m_NameToIndex(0)
    , m_Pages(0)
    , m_PageCount(0)
    , m_DefaultRegion(0)
    , m_DefaultPage(0)
    , m_Error()
    {
        Initialize(texture_set_ddf, regions);
    }

    DefoldAtlasAttachmentLoader::DefoldAtlasAttachmentLoader()
    : m_Regions(0)
    , m_NameToIndex(0)
    , m_Pages(0)
    , m_PageCount(0)
    , m_DefaultRegion(0)
    , m_DefaultPage(0)
    , m_Error()
    {
        Initialize(0, 0);
    }

    DefoldAtlasAttachmentLoader::~DefoldAtlasAttachmentLoader()
    {
        delete m_NameToIndex;
        for (uint32_t i = 0; i < m_PageCount; ++i)
        {
            delete m_Pages[i];
        }
        delete[] m_Pages;
        delete m_DefaultRegion;
        delete m_DefaultPage;
    }

    void DefoldAtlasAttachmentLoader::Initialize(dmGameSystemDDF::TextureSet* texture_set_ddf,
                                                  spine::AtlasRegion* regions)
    {
        m_Regions = regions;

        m_DefaultPage = new spine::AtlasPage("defold-empty-atlas");
        m_DefaultPage->width = 1;
        m_DefaultPage->height = 1;
        m_DefaultRegion = new spine::AtlasRegion();
        m_DefaultRegion->setPage(m_DefaultPage);
        m_DefaultRegion->setU2(1.0f);
        m_DefaultRegion->setV2(1.0f);
        m_DefaultRegion->setOriginalWidth(1);
        m_DefaultRegion->setOriginalHeight(1);
        m_DefaultRegion->setPackedWidth(1);
        m_DefaultRegion->setPackedHeight(1);
        m_DefaultRegion->setRegionWidth(1);
        m_DefaultRegion->setRegionHeight(1);

        if (!texture_set_ddf || !regions)
        {
            return;
        }

        uint32_t animation_count = texture_set_ddf->m_Animations.m_Count;
        m_NameToIndex = new dmHashTable64<uint32_t>();
        m_NameToIndex->SetCapacity(animation_count / 2 + 1, animation_count);
        m_PageCount = animation_count;
        m_Pages = new spine::AtlasPage*[animation_count];

        for (uint32_t i = 0; i < animation_count; ++i)
        {
            dmGameSystemDDF::TextureSetAnimation& animation = texture_set_ddf->m_Animations[i];
            dmhash_t name_hash = dmHashString64(animation.m_Id);
            m_NameToIndex->Put(name_hash, i);

            spine::AtlasRegion& region = regions[i];
            spine::AtlasPage* page = new spine::AtlasPage(animation.m_Id);
            if (region.getDegrees() == 90)
            {
                page->width = SignedTextureExtent((float) animation.m_Height, region.getU2() - region.getU());
                page->height = SignedTextureExtent((float) animation.m_Width, region.getV2() - region.getV());
            }
            else
            {
                page->width = SignedTextureExtent((float) animation.m_Width, region.getU2() - region.getU());
                page->height = SignedTextureExtent((float) animation.m_Height, region.getV2() - region.getV());
            }
            region.setPage(page);
            m_Pages[i] = page;
        }
    }

    spine::AtlasRegion* DefoldAtlasAttachmentLoader::FindRegion(const spine::String& name) const
    {
        if (!m_NameToIndex || name.isEmpty())
        {
            return 0;
        }
        uint32_t* animation_index = m_NameToIndex->Get(dmHashString64(name.buffer()));
        return animation_index ? &m_Regions[*animation_index] : 0;
    }

    void DefoldAtlasAttachmentLoader::RecordMissingRegion(const spine::String& path)
    {
        if (m_Error.isEmpty())
        {
            m_Error = "Region not found: ";
            if (!path.isEmpty())
            {
                m_Error.append(path);
            }
        }
    }

    void DefoldAtlasAttachmentLoader::PopulateSequence(const spine::String& base_path, spine::Sequence& sequence)
    {
        spine::Array<spine::TextureRegion*>& sequence_regions = sequence.getRegions();
        for (size_t i = 0; i < sequence_regions.size(); ++i)
        {
            spine::String path = sequence.getPath(base_path, (int) i);
            spine::AtlasRegion* region = FindRegion(path);
            if (!region)
            {
                if (m_NameToIndex)
                {
                    RecordMissingRegion(path);
                }
                region = m_DefaultRegion;
            }
            sequence_regions[i] = region;
        }
    }

    spine::RegionAttachment* DefoldAtlasAttachmentLoader::newRegionAttachment(spine::Skin& skin,
                                                                                const spine::String& placeholder,
                                                                                const spine::String& name,
                                                                                const spine::String& path,
                                                                                spine::Sequence* sequence)
    {
        SP_UNUSED(skin);
        SP_UNUSED(placeholder);
        PopulateSequence(path, *sequence);
        return new spine::RegionAttachment(name, sequence);
    }

    spine::MeshAttachment* DefoldAtlasAttachmentLoader::newMeshAttachment(spine::Skin& skin,
                                                                            const spine::String& placeholder,
                                                                            const spine::String& name,
                                                                            const spine::String& path,
                                                                            spine::Sequence* sequence)
    {
        SP_UNUSED(skin);
        SP_UNUSED(placeholder);
        PopulateSequence(path, *sequence);
        return new spine::MeshAttachment(name, sequence);
    }

    spine::BoundingBoxAttachment* DefoldAtlasAttachmentLoader::newBoundingBoxAttachment(spine::Skin& skin,
                                                                                          const spine::String& placeholder,
                                                                                          const spine::String& name)
    {
        SP_UNUSED(skin);
        SP_UNUSED(placeholder);
        return new spine::BoundingBoxAttachment(name);
    }

    spine::PathAttachment* DefoldAtlasAttachmentLoader::newPathAttachment(spine::Skin& skin,
                                                                            const spine::String& placeholder,
                                                                            const spine::String& name)
    {
        SP_UNUSED(skin);
        SP_UNUSED(placeholder);
        return new spine::PathAttachment(name);
    }

    spine::PointAttachment* DefoldAtlasAttachmentLoader::newPointAttachment(spine::Skin& skin,
                                                                              const spine::String& placeholder,
                                                                              const spine::String& name)
    {
        SP_UNUSED(skin);
        SP_UNUSED(placeholder);
        return new spine::PointAttachment(name);
    }

    spine::ClippingAttachment* DefoldAtlasAttachmentLoader::newClippingAttachment(spine::Skin& skin,
                                                                                    const spine::String& placeholder,
                                                                                    const spine::String& name)
    {
        SP_UNUSED(skin);
        SP_UNUSED(placeholder);
        return new spine::ClippingAttachment(name);
    }

    const char* DefoldAtlasAttachmentLoader::GetError() const
    {
        return m_Error.buffer() ? m_Error.buffer() : "";
    }

    void DefoldAtlasAttachmentLoader::ClearError()
    {
        m_Error = "";
    }

    void DefoldAtlasAttachmentLoader::SetError(const spine::String& error)
    {
        m_Error = error;
    }

    DefoldAtlasAttachmentLoader* CreateAttachmentLoader(dmGameSystemDDF::TextureSet* texture_set_ddf,
                                                         spine::AtlasRegion* regions)
    {
        return new DefoldAtlasAttachmentLoader(texture_set_ddf, regions);
    }

    DefoldAtlasAttachmentLoader* CreateAttachmentLoader()
    {
        return new DefoldAtlasAttachmentLoader();
    }

    void Dispose(DefoldAtlasAttachmentLoader* loader)
    {
        delete loader;
    }

    spine::SkeletonData* ReadSkeletonData(DefoldAtlasAttachmentLoader* loader, const char* path,
                                          const void* data, size_t size, bool null_terminated)
    {
        loader->ClearError();
        spine::SkeletonData* skeleton = 0;
        const char* ext = path ? strrchr(path, '.') : 0;
        if (ext && (strcmp(ext, ".skel") == 0 || strcmp(ext, ".skelc") == 0))
        {
            if (!data || size < 9)
                loader->SetError("binary skeleton is truncated");
            else if (size > INT_MAX)
                loader->SetError("binary skeleton is too large");
            else
            {
                spine::SkeletonBinary binary(*loader);
                skeleton = binary.readSkeletonData((const unsigned char*)data, (int)size);
                if (!skeleton)
                    loader->SetError(binary.getError());
            }
        }
        else if (data && size && size < SIZE_MAX)
        {
            // Only the JSON reader expects a NUL-terminated buffer.
            char* copy = 0;
            if (!null_terminated)
            {
                copy = new char[size + 1];
                memcpy(copy, data, size);
                copy[size] = 0;
                data = copy;
            }
            spine::SkeletonJson json(*loader);
            skeleton = json.readSkeletonData((const char*)data);
            delete[] copy;
            if (!skeleton)
                loader->SetError(json.getError());
        }

        // The C++ JSON reader can return an empty skeleton for malformed input.
        if (skeleton && skeleton->getBones().size() == 0)
            loader->SetError("Spine skeleton has no root bone");
        if (!skeleton || loader->GetError()[0])
        {
            if (!loader->GetError()[0])
                loader->SetError("Invalid Spine skeleton data");
            dmLogError("Failed to read Spine skeleton for %s: %s", path ? path : "<unknown>", loader->GetError());
            delete skeleton;
            return 0;
        }
        return skeleton;
    }

} // namespace dmSpine
