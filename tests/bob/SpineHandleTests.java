// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license
//
// Unless required by applicable law or agreed to in writing, software distributed
// under the License is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
// CONDITIONS OF ANY KIND, either express or implied. See the License for the
// specific language governing permissions and limitations under the License.

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;

import org.codehaus.jackson.map.ObjectMapper;

import com.dynamo.bob.pipeline.Spine;

/** Preview geometry, ownership and error isolation checks against the host's native Spine plugin. */
public final class SpineHandleTests {
    // The editor can switch the same handle between indexed model previews and expanded geometry.
    private static void checkPreviewGeometry(Path root, byte[] atlas) throws Exception {
        byte[] skeleton = Files.readAllBytes(root.resolve("corrupted/_assets/cases/00_valid_control/case.skel"));
        try (var handle = Spine.SPINE_LoadFileFromBuffer(skeleton, "case.skel", atlas, "test.a.texturesetc")) {
            float[] tint = {0.25f, 0.5f, 1.0f, 0.75f};
            Spine.SPINE_UpdateVertices(handle, 0, null, tint, 1);
            int stride = Spine.SPINE_GetVertexSize();
            int[] indices = Spine.SPINE_GetIndexBuffer(handle);
            BobAssertions.equal(6, indices.length);
            Spine.DrawDesc[] draws = Spine.SPINE_GetDrawDescs(handle);
            BobAssertions.equal(1, draws.length);
            BobAssertions.equal(0, draws[0].m_IndexStart);
            BobAssertions.equal(indices.length, draws[0].m_IndexCount);
            BobAssertions.equal(Math.round(tint[0] * 255), Byte.toUnsignedInt(Spine.SPINE_GetVertexBuffer(handle)[0].r));

            // The native buffer is reused by the next update. Save the original four vertices.
            ByteBuffer vertices = Spine.SPINE_GetVertexBufferByteBuffer(handle);
            BobAssertions.equal(4 * stride, vertices.remaining());
            ByteBuffer indexed = ByteBuffer.allocate(vertices.remaining()).put(vertices).flip();
            Spine.SPINE_UpdateVertices(handle, 0, null, tint, 0);
            BobAssertions.equal(0, Spine.SPINE_GetIndexBuffer(handle).length);
            BobAssertions.equal(0, Spine.SPINE_GetDrawDescs(handle).length);
            ByteBuffer expanded = Spine.SPINE_GetVertexBufferByteBuffer(handle);
            BobAssertions.equal(indices.length * stride, expanded.remaining());
            for (int i = 0; i < indices.length; ++i) {
                BobAssertions.equal(indexed.slice(indices[i] * stride, stride), expanded.slice(i * stride, stride));
            }
        }
    }

    // A later atlas or file-read failure must replace an earlier skeleton error, and successful loads clear it.
    private static void checkLastError(Path root, byte[] data, byte[] atlas) throws Exception {
        try (Spine.SpinePointer handle = Spine.SPINE_LoadFileFromBuffer(new byte[] {0}, "truncated.skel")) {
            throw new AssertionError("Truncated skeleton must fail");
        } catch (Spine.SpineException error) {
            BobAssertions.equal(true, error.getMessage().contains("binary skeleton is truncated"));
        }
        try (Spine.SpinePointer handle = Spine.SPINE_LoadFileFromBuffer(data, "valid.spinejson", new byte[] {(byte) 0xff}, "invalid.texturesetc")) {
            throw new AssertionError("Invalid atlas must fail");
        } catch (Spine.SpineException error) {
            BobAssertions.equal(true, error.getMessage().contains("Failed to load atlas from 'invalid.texturesetc'"));
            BobAssertions.equal(false, error.getMessage().contains("binary skeleton is truncated"));
        }
        for (String[] paths : new String[][] {
                {"missing.spinejson", "build/default/corrupted/_assets/shared/test.a.texturesetc", "missing.spinejson"},
                {"data.spinejson", "missing.texturesetc", "missing.texturesetc"}}) {
            try (Spine.SpinePointer handle = new Spine.SpinePointer(Spine.SPINE_LoadFromPath(
                    root.resolve(paths[0]).toString(), root.resolve(paths[1]).toString()))) {
                BobAssertions.equal(null, handle.getPointer());
                BobAssertions.equal("Failed to read file '" + root.resolve(paths[2]) + "'", Spine.SPINE_GetLastError());
            }
        }
        try (Spine.SpinePointer handle = Spine.SPINE_LoadFileFromBuffer(data, "valid.spinejson", atlas, "valid.texturesetc")) {
            BobAssertions.equal("", Spine.SPINE_GetLastError());
        }
    }

    // Explicit close and the legacy finalizer must never destroy the same native handle twice.
    private static void checkClose(byte[] data) throws Exception {
        Spine.SpinePointer handle = Spine.SPINE_LoadFileFromBuffer(data, "close.spinejson");
        BobAssertions.equal(2, Spine.SPINE_GetAnimations(handle).length);
        handle.close();
        handle.close();
        handle.finalize();
        BobAssertions.equal(null, handle.getPointer());

        Spine.SpinePointer finalized = Spine.SPINE_LoadFileFromBuffer(data, "finalize.spinejson");
        finalized.finalize();
        finalized.close();
        BobAssertions.equal(null, finalized.getPointer());
        new Spine.SpinePointer().close();
    }

    // Exceptional exits from metadata extraction must release the handle without a caller-side finally protocol.
    private static void checkExceptionalClose(byte[] data) throws Exception {
        Spine.SpinePointer handle = Spine.SPINE_LoadFileFromBuffer(data, "exception.spinejson");
        RuntimeException expected = new RuntimeException("metadata extraction failed");
        try (handle) {
            throw expected;
        } catch (RuntimeException error) {
            if (error != expected) {
                throw error;
            }
        }
        BobAssertions.equal(null, handle.getPointer());
        handle.close();
    }

    // Both wrapper overloads must keep each native diagnostic attached to the load that produced it.
    private static void checkConcurrentErrors(byte[] data, byte[] atlas) throws Exception {
        String skeleton = new ObjectMapper().readTree(data).get("skeleton").toString();
        int workers = 8;
        CountDownLatch ready = new CountDownLatch(workers);
        CountDownLatch start = new CountDownLatch(1);
        ArrayList<Future<?>> futures = new ArrayList<>();
        try (var executor = Executors.newFixedThreadPool(workers)) {
            for (int i = 0; i < workers; ++i) {
                String marker = "missing-parent-" + i;
                byte[] invalid = ("{\"skeleton\":" + skeleton + ",\"bones\":[{\"name\":\"child\",\"parent\":\"" + marker + "\"}]}")
                        .getBytes(StandardCharsets.UTF_8);
                futures.add(executor.submit(() -> {
                    ready.countDown();
                    if (!start.await(30, TimeUnit.SECONDS)) {
                        throw new AssertionError("Concurrent loaders did not start");
                    }
                    for (int attempt = 0; attempt < 20; ++attempt) {
                        try (Spine.SpinePointer handle = attempt % 2 == 0
                                ? Spine.SPINE_LoadFileFromBuffer(invalid, "invalid.spinejson")
                                : Spine.SPINE_LoadFileFromBuffer(invalid, "invalid.spinejson", atlas, "atlas.texturesetc")) {
                            throw new AssertionError("Invalid parent must fail loading");
                        } catch (Spine.SpineException error) {
                            if (!error.getMessage().contains(marker)) {
                                throw new AssertionError("Expected " + marker + " in: " + error.getMessage());
                            }
                        }
                    }
                    return null;
                }));
            }
            try {
                BobAssertions.equal(true, ready.await(30, TimeUnit.SECONDS));
            } finally {
                start.countDown();
            }
            for (Future<?> future : futures) {
                future.get(30, TimeUnit.SECONDS);
            }
        }
    }

    // The JNA struct must match the packed native vertex, and unpack to the float layout of the editor's GUI preview.
    private static void checkVertexLayout(byte[] data, byte[] atlas) throws Exception {
        BobAssertions.equal(Spine.SPINE_GetVertexSize(), new Spine.SpineVertex().size());

        String skeleton = new ObjectMapper().readTree(data).get("skeleton").toString();
        byte[] quad = ("{\"skeleton\":" + skeleton + ",\"bones\":[{\"name\":\"root\"}],"
                + "\"slots\":[{\"name\":\"slot\",\"bone\":\"root\",\"attachment\":\"bone\"}],"
                + "\"skins\":[{\"name\":\"default\",\"attachments\":{\"slot\":{\"bone\":{\"width\":32,\"height\":32}}}}],"
                + "\"animations\":{\"idle\":{}}}").getBytes(StandardCharsets.UTF_8);
        float[] identity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        float[] tint = {1.0f, 0.5f, 0.0f, 2.0f}; // Alpha is clamped
        try (Spine.SpinePointer handle = Spine.SPINE_LoadFileFromBuffer(quad, "vertices.spinejson", atlas, "vertices.texturesetc")) {
            Spine.SPINE_UpdateVertices(handle, 0.0f, identity, tint, 0);
            Spine.SpineVertex[] vertices = Spine.SPINE_GetVertexBuffer(handle);
            BobAssertions.equal(6, vertices.length);
            for (Spine.SpineVertex vertex : vertices) {
                float[] gui = vertex.toGuiVertex();
                BobAssertions.equal(16, Math.round(Math.abs(gui[0])));
                BobAssertions.equal(16, Math.round(Math.abs(gui[1])));
                BobAssertions.equal(true, gui[3] >= 0.0f && gui[3] <= 1.0f && gui[4] >= 0.0f && gui[4] <= 1.0f);
                float[] expected = {gui[0], gui[1], 0, gui[3], gui[4], 1, 128 / 255.0f, 0, 1, 0};
                BobAssertions.equal(Arrays.toString(expected), Arrays.toString(gui));
            }
        }
    }

    public static void main(String[] args) throws Exception {
        Path root = Path.of(args[0]);
        try (var paths = Files.list(root.resolve("build/plugins/defold-spine/plugins/lib"))) {
            System.setProperty("jna.library.path", paths.findFirst().orElseThrow().toString());
        }
        byte[] data = Files.readAllBytes(root.resolve("data.spinejson"));
        byte[] atlas = Files.readAllBytes(root.resolve("build/default/corrupted/_assets/shared/test.a.texturesetc"));
        checkPreviewGeometry(root, atlas);
        checkLastError(root, data, atlas);
        checkClose(data);
        checkExceptionalClose(data);
        checkConcurrentErrors(data, atlas);
        checkVertexLayout(data, atlas);
        System.out.println("Preview geometry, native handle ownership and concurrent diagnostics verified");
    }
}
