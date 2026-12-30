# C++ Code Formatting Standard

This document defines the C++ formatting and naming standard for the
project. The goal is consistent, readable, automatically enforceable
C++.

## Core Style

-   Modern C++.
-   4 spaces per indentation level.
-   Never use tabs for indentation.
-   120-column maximum line width.
-   Allman braces.
-   One statement per line.
-   Prefer readable vertical formatting over compressed code.
-   Use `clang-format` for mechanical formatting.

``` cpp
bool Renderer::Initialize()
{
    if (!m_context.Initialize())
    {
        return false;
    }

    CreateSwapchain();
    CreateRenderPass();

    m_initialized = true;
    return true;
}
```

## Braces

Opening braces go on their own line for functions, classes, structs,
namespaces, loops, conditionals, and switches.

``` cpp
if (isVisible)
{
    RenderObject(object);
}
else
{
    SkipObject(object);
}
```

## Naming

Use `PascalCase` for types:

``` cpp
class VulkanRenderer;
struct RenderSettings;
enum class RenderMode;
using FrameIndex = uint32_t;
```

Use `PascalCase` for functions and methods:

``` cpp
void RenderFrame();
void CreateSwapchain();
bool InitializeRenderer();
```

Use `camelCase` for local variables and parameters:

``` cpp
int frameCount = 0;
float deltaTime = 0.0f;
```

Use `m_` plus camelCase for member variables:

``` cpp
VkDevice m_device = VK_NULL_HANDLE;
VkImage m_depthImage = VK_NULL_HANDLE;
bool m_initialized = false;
```

Use `PascalCase` for compile-time constants and enum values:

``` cpp
constexpr uint32_t MaxFramesInFlight = 2;

enum class RenderMode
{
    Wireframe,
    Solid,
    Shaded
};
```

## Files

Use `PascalCase` filenames matching the primary type where practical:

``` text
VulkanRenderer.h
VulkanRenderer.cpp
RenderGraph.h
RenderGraph.cpp
SceneManager.h
SceneManager.cpp
```

Avoid vague names such as `stuff.cpp`, `misc.cpp`, or `common2.cpp`.

## Namespaces

Prefer C++17 nested namespace syntax:

``` cpp
namespace rh::renderer
{

class VulkanRenderer
{
public:
    void RenderFrame();
};

} // namespace rh::renderer
```

## Pointers and References

Attach `*` and `&` to the type:

``` cpp
Mesh* mesh = nullptr;
const Scene& scene = GetScene();
Renderer& renderer = GetRenderer();
```

Use `const` whenever the object should not be modified.

## Function Calls

Short calls can remain on one line:

``` cpp
SetViewport(width, height);
```

Break long calls vertically:

``` cpp
CreateGraphicsPipeline(
    device,
    renderPass,
    pipelineLayout,
    vertexShader,
    fragmentShader,
    pipeline);
```

Do not aggressively pack long parameter lists.

## Control Flow

Use braces and prefer early exits when they reduce nesting.

``` cpp
void Renderer::RenderObject(const RenderObject& object)
{
    if (!object.IsVisible())
    {
        return;
    }

    if (!object.HasMesh())
    {
        return;
    }

    DrawMesh(object.GetMesh());
}
```

Indent case labels:

``` cpp
switch (mode)
{
    case RenderMode::Solid:
        RenderSolid();
        break;

    case RenderMode::Wireframe:
        RenderWireframe();
        break;

    default:
        break;
}
```

## Classes

Recommended organization:

1.  Public types
2.  Constructors/destructor
3.  Public methods
4.  Protected methods/data
5.  Private methods
6.  Private data

``` cpp
class VulkanRenderer
{
public:
    VulkanRenderer();
    ~VulkanRenderer();

    bool Initialize();
    void Shutdown();
    void RenderFrame(const Scene& scene);

private:
    void CreateSwapchain();
    void CreateRenderPass();
    void CreateGraphicsPipeline();

    VulkanContext m_context;
    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE;
    bool m_initialized = false;
};
```

## Initialization

Prefer initialization at declaration when a sensible default exists:

``` cpp
VkDevice m_device = VK_NULL_HANDLE;
uint32_t m_frameIndex = 0;
bool m_initialized = false;
```

Use constructor initializer lists for constructor-dependent state.

## `auto`

Use `auto` when the type is obvious or spelling the type hurts
readability:

``` cpp
auto commandBuffer = CreateCommandBuffer();

for (const auto& object : objects)
{
    RenderObject(object);
}
```

Prefer explicit types when they communicate useful information:

``` cpp
VkResult result = vkCreateDevice(...);
uint32_t imageIndex = 0;
```

## `const`

Use `const` aggressively where it improves correctness.

``` cpp
void Renderer::RenderFrame(const Scene& scene)
{
    const uint32_t frameIndex = GetCurrentFrameIndex();
    const Camera& camera = scene.GetActiveCamera();

    RenderScene(scene, camera, frameIndex);
}
```

Methods that do not modify state should be `const`.

## Includes

Preferred order:

1.  Corresponding header
2.  Project headers
3.  Third-party headers
4.  Standard-library headers

``` cpp
#include "VulkanRenderer.h"

#include "RenderGraph.h"
#include "Scene.h"

#include <glm/glm.hpp>
#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <vector>
```

Do not rely on transitive includes.

## Comments

Comments should explain why, not simply repeat the code.

Bad:

``` cpp
// Increment frame index.
++m_frameIndex;
```

Better:

``` cpp
// Keep the index within the set of per-frame synchronization resources.
m_frameIndex = (m_frameIndex + 1) % MaxFramesInFlight;
```

Keep comments current.

## Vulkan Formatting

Vulkan initialization should favor explicit, readable formatting:

``` cpp
VkPipelineRasterizationStateCreateInfo rasterizer{};
rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
rasterizer.depthClampEnable = VK_FALSE;
rasterizer.rasterizerDiscardEnable = VK_FALSE;
rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
rasterizer.lineWidth = 1.0f;
rasterizer.cullMode = VK_CULL_MODE_BACK_BIT;
rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
rasterizer.depthBiasEnable = VK_FALSE;
```

Long Vulkan calls should expand vertically:

``` cpp
vkCmdDrawIndexed(
    commandBuffer,
    mesh.GetIndexCount(),
    1,
    0,
    0,
    0);
```

Do not compress Vulkan code merely to reduce line count.

## Error Handling

Handle failure near where it occurs and do not silently discard
meaningful Vulkan return values.

``` cpp
const VkResult result = vkCreateDevice(
    physicalDevice,
    &createInfo,
    nullptr,
    &m_device);

if (result != VK_SUCCESS)
{
    return false;
}
```

## Header Guards

Prefer `#pragma once`.

``` cpp
#pragma once

#include <vulkan/vulkan.h>
```

## `.clang-format`

Place this file at the repository root:

``` yaml
BasedOnStyle: LLVM

Language: Cpp
Standard: Latest

IndentWidth: 4
TabWidth: 4
UseTab: Never

ColumnLimit: 120

BreakBeforeBraces: Allman

AllowShortFunctionsOnASingleLine: Empty
AllowShortIfStatementsOnASingleLine: Never
AllowShortLoopsOnASingleLine: false
AllowShortBlocksOnASingleLine: Never

PointerAlignment: Left
ReferenceAlignment: Left
DerivePointerAlignment: false

SpaceBeforeParens: ControlStatements

IndentCaseLabels: true

BinPackArguments: false
BinPackParameters: false

AlignAfterOpenBracket: Align
AlignOperands: Align

SortIncludes: CaseSensitive
IncludeBlocks: Regroup

KeepEmptyLinesAtTheStartOfBlocks: false
MaxEmptyLinesToKeep: 1

NamespaceIndentation: None
FixNamespaceComments: true

AccessModifierOffset: -4
```

## Automated Formatting

Use `clang-format` rather than manually reproducing the formatting
standard.

``` text
clang-format -i SourceFile.cpp
```

Format-on-save is encouraged when the IDE uses the repository
`.clang-format`.

## AI / Codex Rules

AI-generated code follows exactly the same standard as human-written
code.

When generating or modifying C++:

-   Respect the repository `.clang-format`.
-   Do not introduce another brace style.
-   Follow the established naming conventions.
-   Do not reformat unrelated files as part of a functional change.
-   Avoid mixing large formatting-only changes with behavioral changes.
-   Preserve public API naming unless the task explicitly requires an
    API change.
-   Prefer existing project abstractions and terminology.
-   Run `clang-format` on modified C++ files before considering the task
    complete.
-   Do not manually fight the formatter.

If older code conflicts with this document, avoid opportunistically
reformatting an entire subsystem during an unrelated change. Large
formatting migrations should be deliberate and separate.

## Standard Summary

The project standard is:

**Allman braces, 4-space indentation, 120-column limit, PascalCase
types/functions, camelCase locals, `m_` member variables, and automatic
formatting with `clang-format`.**

Consistency is more important than personal whitespace preferences.
