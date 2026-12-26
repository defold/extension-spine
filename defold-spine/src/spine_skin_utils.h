#pragma once

#include <spine/Array.h>
#include <spine/Attachment.h>
#include <spine/Skeleton.h>
#include <spine/Skin.h>
#include <spine/Slot.h>

namespace dmSpine
{
    // Clearing the last skin owner also clears matching poses on the caller.
    // Other skeletons keep their current poses until they change them.
    static inline void DetachAttachment(spine::Skeleton* skeleton, spine::Attachment* attachment)
    {
        spine::Array<spine::Slot*>& slots = skeleton->getSlots();
        for (size_t i = 0; i < slots.size(); ++i)
        {
            spine::SlotPose& pose = slots[i]->getPose();
            spine::SlotPose& applied_pose = slots[i]->getAppliedPose();
            if (pose.getAttachment() == attachment)
            {
                pose.setAttachment(0);
            }
            if (&applied_pose != &pose && applied_pose.getAttachment() == attachment)
            {
                applied_pose.setAttachment(0);
            }
        }
    }

    enum SkinOperation
    {
        SKIN_ADD,
        SKIN_COPY,
    };

    // Timelines and linked meshes can still refer to displaced originals.
    // Runtime copies are owned directly by their skins and slot poses.
    static inline void RetainOriginal(spine::Array<spine::Attachment*>& retained, spine::Attachment* attachment)
    {
        if (attachment->isSkinCopy())
            return;

        attachment->reference();
        retained.add(attachment);
    }

    static inline void MergeSkin(spine::Array<spine::Attachment*>& retained, spine::Skeleton* skeleton, spine::Skin* dest, spine::Skin* source, SkinOperation operation)
    {
        spine::Skin::AttachmentMap::Entries entries = source->getAttachments();
        while (entries.hasNext())
        {
            spine::Skin::AttachmentMap::Entry& entry = entries.next();
            spine::Attachment* old = dest->getAttachment(entry._slotIndex, entry._placeholder);
            if (old && old->getSkinRefCount() == 1 && (operation == SKIN_COPY || old != entry._attachment))
                RetainOriginal(retained, old);
        }

        if (operation == SKIN_COPY)
            dest->copySkin(*source);
        else
            dest->addSkin(*source);

        if (skeleton->getSkin() == dest)
            skeleton->updateCache();
    }

    static inline void ClearSkinAttachments(spine::Array<spine::Attachment*>& retained, spine::Skeleton* skeleton, spine::Skin* skin)
    {
        // Restart iteration after every removal because AttachmentMap iterators
        // are invalidated by removeAttachment. This also identifies
        // the final skin reference when one attachment has multiple entries.
        while (true)
        {
            spine::Skin::AttachmentMap::Entries entries = skin->getAttachments();
            if (!entries.hasNext())
            {
                break;
            }

            spine::Skin::AttachmentMap::Entry entry = entries.next();
            spine::Attachment* attachment = entry._attachment;
            if (attachment && attachment->getSkinRefCount() == 1)
            {
                RetainOriginal(retained, attachment);
                DetachAttachment(skeleton, attachment);
            }

            skin->removeAttachment(entry._slotIndex, entry._placeholder);
        }

        skin->getBones().clear();
        skin->getConstraints().clear();

        if (skeleton->getSkin() == skin)
        {
            skeleton->updateCache();
            skeleton->setupPoseSlots();
        }
    }
}
