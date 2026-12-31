// Copyright 2026 The Defold Foundation
// Licensed under the Defold License version 1.0. See LICENSE.

// From the repository root, compile and run with
// c++ -std=c++11 -Idefold-spine/include tests/native/test_skin.cpp defold-spine/commonsrc/spine/*.cpp -o /tmp/test_spine_skin
// /tmp/test_spine_skin

#include <stdio.h>
#include <stdlib.h>
#include <spine/spine.h>
#include "../../defold-spine/src/spine_skin_utils.h"

namespace spine
{
    SpineExtension* getDefaultExtension()
    {
        return new DefaultSpineExtension();
    }
}

class CountedPoint : public spine::PointAttachment
{
public:
    explicit CountedPoint(int& live) : PointAttachment("point"), m_Live(live) { ++m_Live; }
    ~CountedPoint() override { --m_Live; }

    spine::Attachment& copy() override
    {
        CountedPoint* point = new CountedPoint(m_Live);
        point->setTimelineAttachment(getTimelineAttachment());
        return *point;
    }

private:
    int& m_Live;
};

// Copies must survive replacement until the last skin, ordinary pose and
// constrained pose let go. Repeated copies into an unused skin stay bounded.
static bool TestCopyLifetime(int& live)
{
    using namespace spine;
    using namespace dmSpine;
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    SlotData* slot = new SlotData(0, "slot", *data.getBones()[0]);
    slot->setAttachmentName("point");
    data.getSlots().add(slot);
    Skin source("source"), dest("dest"), shared("shared");
    source.setAttachment(0, "point", new CountedPoint(live));
    Skeleton a(data), b(data);
    Array<Attachment*> retained;
    for (int i = 0; i < 1000; ++i)
        MergeSkin(retained, &a, &dest, &source, SKIN_COPY);
    if (live != 2 || retained.size() != 0)
        return false;

    a.setSkin(&dest);
    b.setSkin(&dest);
    Slot& other = *b.getSlots()[0];
    other.constrained();
    other.resetConstrained();
    Attachment* old = dest.getAttachment(0, "point");
    MergeSkin(retained, &a, &shared, &dest, SKIN_ADD);
    MergeSkin(retained, &a, &dest, &source, SKIN_COPY);
    if (live != 3 || a.getSlots()[0]->getPose().getAttachment() != old || other.getAppliedPose().getAttachment() != old)
        return false;
    ClearSkinAttachments(retained, &a, &shared);
    if (a.getSlots()[0]->getPose().getAttachment() || other.getPose().getAttachment() != old)
        return false;
    other.getPose().setAttachment(NULL);
    if (live != 3)
        return false;
    other.resetConstrained();
    if (live != 2)
        return false;

    // Replacing a copy with a shared original keeps the copy in the first
    // skeleton only until its pose is reset.
    a.setupPoseSlots();
    MergeSkin(retained, &a, &dest, &source, SKIN_ADD);
    if (live != 2)
        return false;
    a.setupPoseSlots();
    if (live != 1 || retained.size() != 0)
        return false;

    // A linked copy still points to the imported original after its source
    // skin is cleared. That original must remain owned by the scene.
    MergeSkin(retained, &a, &dest, &source, SKIN_COPY);
    a.setupPoseSlots();
    ClearSkinAttachments(retained, &a, &source);
    if (retained.size() != 1 || dest.getAttachment(0, "point")->getTimelineAttachment() != retained[0])
        return false;
    ClearSkinAttachments(retained, &a, &dest);
    if (live != 1 || retained.size() != 1)
        return false;
    retained[0]->dereference();
    delete retained[0];
    return true;
}

static bool TestClearActiveSkin()
{
    using namespace spine;
    using namespace dmSpine;
    SkeletonData data;
    data.getBones().add(new BoneData(0, "root", 0));
    data.getSlots().add(new SlotData(0, "tint", *data.getBones()[0]));
    SlotData* slot = new SlotData(1, "hat", *data.getBones()[0]);
    slot->setAttachmentName("hat");
    data.getSlots().add(slot);
    Skin base("default"), source("source"), worn("worn");
    data.setDefaultSkin(&base);
    base.setAttachment(1, "hat", new PointAttachment("default-hat"));
    source.setAttachment(1, "hat", new PointAttachment("custom-hat"));
    worn.addSkin(source);
    Skeleton skeleton(data);
    skeleton.setSkin(&worn);
    SlotPose& tint = skeleton.getSlots()[0]->getPose();
    tint.getColor().set(0.25f, 0.5f, 1, 0.4f);
    tint.setSequenceIndex(3);
    Array<Slot*>& order = skeleton.getDrawOrder().getPose();
    order[0] = skeleton.getSlots()[1];
    order[1] = skeleton.getSlots()[0];

    Array<Attachment*> retained;
    ClearSkinAttachments(retained, &skeleton, &worn);
    return skeleton.getSlots()[1]->getPose().getAttachment() == base.getAttachment(1, "hat") &&
           tint.getColor().r == 0.25f && tint.getColor().a == 0.4f &&
           tint.getSequenceIndex() == 3 && order[0] == skeleton.getSlots()[1];
}

int main()
{
    if (!TestClearActiveSkin())
    {
        fprintf(stderr, "Clearing the active skin changed unrelated slot state or lost its fallback attachment\n");
        return EXIT_FAILURE;
    }
    int live = 0;
    if (TestCopyLifetime(live) && live == 0)
        return EXIT_SUCCESS;
    fprintf(stderr, "Unexpected skin copy lifetime (%d attachments still alive)\n", live);
    return EXIT_FAILURE;
}
