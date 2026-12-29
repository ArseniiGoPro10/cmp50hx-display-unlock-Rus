#define VK_NO_PROTOTYPES
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <vulkan/vulkan.h>

/* loaded function pointers */
static PFN_vkGetInstanceProcAddr pGetInstanceProcAddr;
static PFN_vkCreateInstance pCreateInstance;
static PFN_vkEnumeratePhysicalDevices pEnumeratePhysicalDevices;
static PFN_vkGetPhysicalDeviceProperties pGetPhysicalDeviceProperties;
static PFN_vkGetPhysicalDeviceQueueFamilyProperties pGetPhysicalDeviceQueueFamilyProperties;
static PFN_vkGetPhysicalDeviceMemoryProperties pGetPhysicalDeviceMemoryProperties;
static PFN_vkEnumerateDeviceExtensionProperties pEnumerateDeviceExtensionProperties;
static PFN_vkCreateDevice pCreateDevice;
static PFN_vkGetDeviceProcAddr pGetDeviceProcAddr;
static PFN_vkDestroyInstance pDestroyInstance;
static PFN_vkDestroyDevice pDestroyDevice;
static PFN_vkGetDeviceQueue pGetDeviceQueue;
static PFN_vkCreateBuffer pCreateBuffer;
static PFN_vkGetBufferMemoryRequirements pGetBufferMemoryRequirements;
static PFN_vkAllocateMemory pAllocateMemory;
static PFN_vkBindBufferMemory pBindBufferMemory;
static PFN_vkMapMemory pMapMemory;
static PFN_vkUnmapMemory pUnmapMemory;
static PFN_vkFreeMemory pFreeMemory;
static PFN_vkDestroyBuffer pDestroyBuffer;
static PFN_vkGetBufferDeviceAddress pGetBufferDeviceAddress;
static PFN_vkCreateAccelerationStructureKHR pCreateAccelerationStructureKHR;
static PFN_vkDestroyAccelerationStructureKHR pDestroyAccelerationStructureKHR;
static PFN_vkGetAccelerationStructureBuildSizesKHR pGetAccelerationStructureBuildSizesKHR;
static PFN_vkGetAccelerationStructureDeviceAddressKHR pGetAccelerationStructureDeviceAddressKHR;
static PFN_vkCmdBuildAccelerationStructuresKHR pCmdBuildAccelerationStructuresKHR;
static PFN_vkCreateShaderModule pCreateShaderModule;
static PFN_vkCreateDescriptorSetLayout pCreateDescriptorSetLayout;
static PFN_vkCreatePipelineLayout pCreatePipelineLayout;
static PFN_vkCreateComputePipelines pCreateComputePipelines;
static PFN_vkCreateDescriptorPool pCreateDescriptorPool;
static PFN_vkAllocateDescriptorSets pAllocateDescriptorSets;
static PFN_vkUpdateDescriptorSets pUpdateDescriptorSets;
static PFN_vkCreateCommandPool pCreateCommandPool;
static PFN_vkAllocateCommandBuffers pAllocateCommandBuffers;
static PFN_vkBeginCommandBuffer pBeginCommandBuffer;
static PFN_vkEndCommandBuffer pEndCommandBuffer;
static PFN_vkCmdBindPipeline pCmdBindPipeline;
static PFN_vkCmdBindDescriptorSets pCmdBindDescriptorSets;
static PFN_vkCmdDispatch pCmdDispatch;
static PFN_vkCmdPipelineBarrier pCmdPipelineBarrier;
static PFN_vkCmdCopyBuffer pCmdCopyBuffer;
static PFN_vkQueueSubmit pQueueSubmit;
static PFN_vkQueueWaitIdle pQueueWaitIdle;

#define LOAD_DEV(name) do { p##name = (PFN_vk##name)pGetDeviceProcAddr(dev, "vk" #name); if (!p##name) { printf("missing " #name "\n"); return 3; } } while (0)

static uint32_t mem_type(VkPhysicalDevice pd, uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp; pGetPhysicalDeviceMemoryProperties(pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    return 0xffffffffu;
}

static int make_buf(VkDevice dev, VkPhysicalDevice pd, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, VkBuffer *buf, VkDeviceMemory *mem) {
    VkBufferCreateInfo ci; memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO; ci.size = size; ci.usage = usage; ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (pCreateBuffer(dev, &ci, NULL, buf) != VK_SUCCESS) return -1;
    VkMemoryRequirements mr; pGetBufferMemoryRequirements(dev, *buf, &mr);
    VkMemoryAllocateFlagsInfo fi; memset(&fi, 0, sizeof(fi));
    fi.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO; fi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    VkMemoryAllocateInfo ai; memset(&ai, 0, sizeof(ai));
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO; ai.allocationSize = mr.size;
    ai.memoryTypeIndex = mem_type(pd, mr.memoryTypeBits, props);
    if ((usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) != 0) ai.pNext = &fi;
    if (ai.memoryTypeIndex == 0xffffffffu) return -1;
    if (pAllocateMemory(dev, &ai, NULL, mem) != VK_SUCCESS) return -1;
    return pBindBufferMemory(dev, *buf, *mem, 0) == VK_SUCCESS ? 0 : -1;
}

int main(int argc, char **argv) {
    int groups = argc > 1 ? atoi(argv[1]) : 512;
    int iters = argc > 2 ? atoi(argv[2]) : 200;
    const char *spv_path = argc > 3 ? argv[3] : "C:\\TEST\\rt_stress\\rt_query.spv";

    HMODULE dll = LoadLibraryA("vulkan-1.dll");
    if (!dll) { printf("LoadLibrary vulkan-1.dll failed\n"); return 1; }
    pGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)GetProcAddress(dll, "vkGetInstanceProcAddr");
    if (!pGetInstanceProcAddr) { printf("no vkGetInstanceProcAddr\n"); return 1; }

    VkApplicationInfo app; memset(&app, 0, sizeof(app));
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO; app.pApplicationName = "rt_stress"; app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo ici; memset(&ici, 0, sizeof(ici));
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO; ici.pApplicationInfo = &app;
    VkInstance inst = VK_NULL_HANDLE;
    pCreateInstance = (PFN_vkCreateInstance)pGetInstanceProcAddr(NULL, "vkCreateInstance");
    if (!pCreateInstance || pCreateInstance(&ici, NULL, &inst) != VK_SUCCESS) { printf("vkCreateInstance failed\n"); return 1; }
#define LOAD_INST(name) p##name = (PFN_vk##name)pGetInstanceProcAddr(inst, "vk" #name)
    LOAD_INST(EnumeratePhysicalDevices); LOAD_INST(GetPhysicalDeviceProperties); LOAD_INST(GetPhysicalDeviceQueueFamilyProperties);
    LOAD_INST(GetPhysicalDeviceMemoryProperties); LOAD_INST(EnumerateDeviceExtensionProperties); LOAD_INST(CreateDevice);
    LOAD_INST(GetDeviceProcAddr); LOAD_INST(DestroyInstance);
    uint32_t nd = 0; pEnumeratePhysicalDevices(inst, &nd, NULL);
    VkPhysicalDevice *pds = (VkPhysicalDevice *)malloc(sizeof(VkPhysicalDevice) * nd);
    pEnumeratePhysicalDevices(inst, &nd, pds);
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    for (uint32_t i = 0; i < nd; i++) {
        VkPhysicalDeviceProperties pp; pGetPhysicalDeviceProperties(pds[i], &pp);
        printf("dev %u: %s (vendor %04x device %04x api %u.%u.%u)\n", i, pp.deviceName, pp.vendorID, pp.deviceID,
               pp.apiVersion >> 22, (pp.apiVersion >> 12) & 0x3FF, pp.apiVersion & 0xFFF);
        if (pp.vendorID == 0x10de && strstr(pp.deviceName, "CMP 50HX")) pd = pds[i];
    }
    if (!pd) { printf("CMP 50HX Vulkan device not found\n"); return 2; }
    uint32_t nq = 0; pGetPhysicalDeviceQueueFamilyProperties(pd, &nq, NULL);
    VkQueueFamilyProperties *qfs = (VkQueueFamilyProperties *)malloc(sizeof(VkQueueFamilyProperties) * nq);
    pGetPhysicalDeviceQueueFamilyProperties(pd, &nq, qfs);
    uint32_t qfi = 0; int foundq = 0;
    for (uint32_t i = 0; i < nq; i++) if (qfs[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qfi = i; foundq = 1; break; }
    if (!foundq) { printf("no compute queue\n"); return 2; }

    const char *exts[3] = { VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME };
    VkPhysicalDeviceVulkan12Features f12; memset(&f12, 0, sizeof(f12));
    f12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES; f12.bufferDeviceAddress = VK_TRUE;
    VkPhysicalDeviceAccelerationStructureFeaturesKHR fas; memset(&fas, 0, sizeof(fas));
    fas.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR; fas.pNext = &f12; fas.accelerationStructure = VK_TRUE;
    VkPhysicalDeviceRayQueryFeaturesKHR frq; memset(&frq, 0, sizeof(frq));
    frq.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR; frq.pNext = &fas; frq.rayQuery = VK_TRUE;
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci; memset(&qci, 0, sizeof(qci));
    qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO; qci.queueFamilyIndex = qfi; qci.queueCount = 1; qci.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci; memset(&dci, 0, sizeof(dci));
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO; dci.pNext = &frq; dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = 3; dci.ppEnabledExtensionNames = exts;
    VkDevice dev = VK_NULL_HANDLE;
    VkResult vr = pCreateDevice(pd, &dci, NULL, &dev);
    printf("vkCreateDevice = %d\n", vr);
    if (vr != VK_SUCCESS) return 2;
    LOAD_INST(DestroyDevice);
    LOAD_DEV(GetDeviceQueue); LOAD_DEV(CreateBuffer); LOAD_DEV(GetBufferMemoryRequirements); LOAD_DEV(AllocateMemory);
    LOAD_DEV(BindBufferMemory); LOAD_DEV(MapMemory); LOAD_DEV(UnmapMemory); LOAD_DEV(FreeMemory); LOAD_DEV(DestroyBuffer);
    LOAD_DEV(GetBufferDeviceAddress); LOAD_DEV(CreateAccelerationStructureKHR); LOAD_DEV(DestroyAccelerationStructureKHR);
    LOAD_DEV(GetAccelerationStructureBuildSizesKHR); LOAD_DEV(GetAccelerationStructureDeviceAddressKHR); LOAD_DEV(CmdBuildAccelerationStructuresKHR);
    LOAD_DEV(CreateShaderModule); LOAD_DEV(CreateDescriptorSetLayout); LOAD_DEV(CreatePipelineLayout); LOAD_DEV(CreateComputePipelines);
    LOAD_DEV(CreateDescriptorPool); LOAD_DEV(AllocateDescriptorSets); LOAD_DEV(UpdateDescriptorSets); LOAD_DEV(CreateCommandPool);
    LOAD_DEV(AllocateCommandBuffers); LOAD_DEV(BeginCommandBuffer); LOAD_DEV(EndCommandBuffer); LOAD_DEV(CmdBindPipeline);
    LOAD_DEV(CmdBindDescriptorSets); LOAD_DEV(CmdDispatch); LOAD_DEV(CmdPipelineBarrier); LOAD_DEV(CmdCopyBuffer); LOAD_DEV(QueueSubmit); LOAD_DEV(QueueWaitIdle);
    VkQueue queue = VK_NULL_HANDLE; pGetDeviceQueue(dev, qfi, 0, &queue);

    /* geometry: huge triangle on z=0 plane */
    float verts[9] = { -50.0f, -50.0f, 0.0f, 50.0f, -50.0f, 0.0f, 0.0f, 50.0f, 0.0f };
    VkBuffer vbuf; VkDeviceMemory vmem;
    if (make_buf(dev, pd, sizeof(verts), VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &vbuf, &vmem) != 0) { printf("vbuf fail\n"); return 3; }
    void *p; pMapMemory(dev, vmem, 0, sizeof(verts), 0, &p); memcpy(p, verts, sizeof(verts)); pUnmapMemory(dev, vmem);
    VkBufferDeviceAddressInfo bdai; memset(&bdai, 0, sizeof(bdai)); bdai.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO; bdai.buffer = vbuf;
    VkDeviceAddress vaddr = pGetBufferDeviceAddress(dev, &bdai);

    VkAccelerationStructureGeometryKHR geom; memset(&geom, 0, sizeof(geom));
    geom.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    geom.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
    geom.geometry.triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
    geom.geometry.triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
    geom.geometry.triangles.vertexData.deviceAddress = vaddr;
    geom.geometry.triangles.vertexStride = 12;
    geom.geometry.triangles.maxVertex = 2;
    geom.geometry.triangles.indexType = VK_INDEX_TYPE_NONE_KHR;
    geom.geometry.triangles.transformData.deviceAddress = 0;
    geom.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;

    VkAccelerationStructureBuildGeometryInfoKHR bi; memset(&bi, 0, sizeof(bi));
    bi.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    bi.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR; bi.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    bi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR; bi.geometryCount = 1; bi.pGeometries = &geom;
    uint32_t primCount = 1;
    VkAccelerationStructureBuildSizesInfoKHR bs; memset(&bs, 0, sizeof(bs));
    bs.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    pGetAccelerationStructureBuildSizesKHR(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &bi, &primCount, &bs);
    VkBuffer blasBuf; VkDeviceMemory blasMem;
    if (make_buf(dev, pd, bs.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &blasBuf, &blasMem) != 0) { printf("blas buf fail\n"); return 3; }
    VkAccelerationStructureCreateInfoKHR aci; memset(&aci, 0, sizeof(aci));
    aci.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR; aci.buffer = blasBuf; aci.size = bs.accelerationStructureSize;
    aci.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    VkAccelerationStructureKHR blas = VK_NULL_HANDLE;
    if (pCreateAccelerationStructureKHR(dev, &aci, NULL, &blas) != VK_SUCCESS) { printf("blas create fail\n"); return 3; }
    VkBuffer scratch; VkDeviceMemory scratchMem;
    if (make_buf(dev, pd, bs.buildScratchSize + 512, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &scratch, &scratchMem) != 0) { printf("scratch fail\n"); return 3; }
    bdai.buffer = scratch; VkDeviceAddress saddr = pGetBufferDeviceAddress(dev, &bdai);
    saddr = (saddr + 255) & ~(VkDeviceAddress)255;

    /* TLAS */
    VkBuffer instBuf; VkDeviceMemory instMem;
    if (make_buf(dev, pd, sizeof(VkAccelerationStructureInstanceKHR), VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &instBuf, &instMem) != 0) { printf("inst buf fail\n"); return 3; }
    VkAccelerationStructureDeviceAddressInfoKHR dai; memset(&dai, 0, sizeof(dai));
    dai.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR; dai.accelerationStructure = blas;
    VkDeviceAddress blasAddr = pGetAccelerationStructureDeviceAddressKHR(dev, &dai);
    pMapMemory(dev, instMem, 0, sizeof(VkAccelerationStructureInstanceKHR), 0, &p);
    memset(p, 0, sizeof(VkAccelerationStructureInstanceKHR));
    VkAccelerationStructureInstanceKHR *instp = (VkAccelerationStructureInstanceKHR *)p;
    instp->transform.matrix[0][0] = 1.0f; instp->transform.matrix[1][1] = 1.0f; instp->transform.matrix[2][2] = 1.0f;
    instp->instanceCustomIndex = 0; instp->mask = 0xFF; instp->instanceShaderBindingTableRecordOffset = 0; instp->flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
    instp->accelerationStructureReference = blasAddr;
    pUnmapMemory(dev, instMem);
    bdai.buffer = instBuf; VkDeviceAddress instAddr = pGetBufferDeviceAddress(dev, &bdai);

    VkAccelerationStructureGeometryKHR geomi; memset(&geomi, 0, sizeof(geomi));
    geomi.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    geomi.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    geomi.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    geomi.geometry.instances.arrayOfPointers = VK_FALSE; geomi.geometry.instances.data.deviceAddress = instAddr;
    VkAccelerationStructureBuildGeometryInfoKHR tbi; memset(&tbi, 0, sizeof(tbi));
    tbi.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    tbi.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR; tbi.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    tbi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR; tbi.geometryCount = 1; tbi.pGeometries = &geomi;
    VkAccelerationStructureBuildSizesInfoKHR ts; memset(&ts, 0, sizeof(ts));
    ts.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    pGetAccelerationStructureBuildSizesKHR(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &tbi, &primCount, &ts);
    VkBuffer tlasBuf; VkDeviceMemory tlasMem;
    if (make_buf(dev, pd, ts.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &tlasBuf, &tlasMem) != 0) { printf("tlas buf fail\n"); return 3; }
    aci.buffer = tlasBuf; aci.size = ts.accelerationStructureSize; aci.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    VkAccelerationStructureKHR tlas = VK_NULL_HANDLE;
    if (pCreateAccelerationStructureKHR(dev, &aci, NULL, &tlas) != VK_SUCCESS) { printf("tlas create fail\n"); return 3; }
    VkBuffer tscratch; VkDeviceMemory tscratchMem;
    if (make_buf(dev, pd, ts.buildScratchSize + 512, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &tscratch, &tscratchMem) != 0) { printf("t scratch fail\n"); return 3; }
    bdai.buffer = tscratch; VkDeviceAddress tsaddr = pGetBufferDeviceAddress(dev, &bdai);
    tsaddr = (tsaddr + 255) & ~(VkDeviceAddress)255;

    /* output + staging buffers */
    VkBuffer outBuf, stgBuf; VkDeviceMemory outMem, stgMem;
    if (make_buf(dev, pd, 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &outBuf, &outMem) != 0) { printf("out fail\n"); return 3; }
    if (make_buf(dev, pd, 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &stgBuf, &stgMem) != 0) { printf("stg fail\n"); return 3; }
    pMapMemory(dev, stgMem, 0, 16, 0, &p); memset(p, 0, 16); pUnmapMemory(dev, stgMem);

    /* command pool */
    VkCommandPoolCreateInfo cpci; memset(&cpci, 0, sizeof(cpci));
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO; cpci.queueFamilyIndex = qfi; cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool cpool; pCreateCommandPool(dev, &cpci, NULL, &cpool);
    VkCommandBufferAllocateInfo cbai; memset(&cbai, 0, sizeof(cbai));
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO; cbai.commandPool = cpool; cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; cbai.commandBufferCount = 1;
    VkCommandBuffer cmd; pAllocateCommandBuffers(dev, &cbai, &cmd);

    /* build AS */
    VkCommandBufferBeginInfo cbi; memset(&cbi, 0, sizeof(cbi)); cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO; cbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    pBeginCommandBuffer(cmd, &cbi);
    VkAccelerationStructureBuildRangeInfoKHR range; memset(&range, 0, sizeof(range)); range.primitiveCount = 1;
    const VkAccelerationStructureBuildRangeInfoKHR *prange = &range;
    bi.dstAccelerationStructure = blas; bi.scratchData.deviceAddress = saddr;
    pCmdBuildAccelerationStructuresKHR(cmd, 1, &bi, &prange);
    VkMemoryBarrier mb; memset(&mb, 0, sizeof(mb));
    mb.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER; mb.srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    mb.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    pCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, 0, 1, &mb, 0, NULL, 0, NULL);
    tbi.dstAccelerationStructure = tlas; tbi.scratchData.deviceAddress = tsaddr;
    pCmdBuildAccelerationStructuresKHR(cmd, 1, &tbi, &prange);
    mb.srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR; mb.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    pCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    pEndCommandBuffer(cmd);
    VkSubmitInfo si; memset(&si, 0, sizeof(si)); si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO; si.commandBufferCount = 1; si.pCommandBuffers = &cmd;
    vr = pQueueSubmit(queue, 1, &si, VK_NULL_HANDLE); if (vr != VK_SUCCESS) { printf("submit build fail %d\n", vr); return 4; }
    vr = pQueueWaitIdle(queue); if (vr != VK_SUCCESS) { printf("wait build fail %d\n", vr); return 4; }
    printf("AS built OK (blas size %llu, tlas size %llu)\n", (unsigned long long)bs.accelerationStructureSize, (unsigned long long)ts.accelerationStructureSize);

    /* load SPIR-V */
    FILE *fp = fopen(spv_path, "rb");
    if (!fp) { printf("open spv failed: %s\n", spv_path); return 4; }
    fseek(fp, 0, SEEK_END); long spvLen = ftell(fp); fseek(fp, 0, SEEK_SET);
    uint32_t *spv = (uint32_t *)malloc(spvLen); fread(spv, 1, spvLen, fp); fclose(fp);
    VkShaderModuleCreateInfo smci; memset(&smci, 0, sizeof(smci));
    smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO; smci.codeSize = spvLen; smci.pCode = spv;
    VkShaderModule sm; if (pCreateShaderModule(dev, &smci, NULL, &sm) != VK_SUCCESS) { printf("shader module fail\n"); return 4; }

    /* descriptor set layout */
    VkDescriptorSetLayoutBinding lb[2]; memset(lb, 0, sizeof(lb));
    lb[0].binding = 0; lb[0].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR; lb[0].descriptorCount = 1; lb[0].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    lb[1].binding = 1; lb[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; lb[1].descriptorCount = 1; lb[1].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    VkDescriptorSetLayoutCreateInfo dlci; memset(&dlci, 0, sizeof(dlci));
    dlci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO; dlci.bindingCount = 2; dlci.pBindings = lb;
    VkDescriptorSetLayout dsl; pCreateDescriptorSetLayout(dev, &dlci, NULL, &dsl);
    VkPipelineLayoutCreateInfo plci; memset(&plci, 0, sizeof(plci));
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO; plci.setLayoutCount = 1; plci.pSetLayouts = &dsl;
    VkPipelineLayout pl; pCreatePipelineLayout(dev, &plci, NULL, &pl);
    VkComputePipelineCreateInfo cpci2; memset(&cpci2, 0, sizeof(cpci2));
    cpci2.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO; cpci2.layout = pl;
    cpci2.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO; cpci2.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; cpci2.stage.module = sm; cpci2.stage.pName = "main";
    VkPipeline pipe; vr = pCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci2, NULL, &pipe);
    if (vr != VK_SUCCESS) { printf("create pipeline fail %d\n", vr); return 4; }

    /* descriptor pool/set */
    VkDescriptorPoolSize ps[2]; ps[0].type = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR; ps[0].descriptorCount = 1; ps[1].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; ps[1].descriptorCount = 1;
    VkDescriptorPoolCreateInfo dpci; memset(&dpci, 0, sizeof(dpci));
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO; dpci.maxSets = 1; dpci.poolSizeCount = 2; dpci.pPoolSizes = ps;
    VkDescriptorPool dp; pCreateDescriptorPool(dev, &dpci, NULL, &dp);
    VkDescriptorSetAllocateInfo dsai; memset(&dsai, 0, sizeof(dsai));
    dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO; dsai.descriptorPool = dp; dsai.descriptorSetCount = 1; dsai.pSetLayouts = &dsl;
    VkDescriptorSet ds; pAllocateDescriptorSets(dev, &dsai, &ds);
    VkWriteDescriptorSetAccelerationStructureKHR aw; memset(&aw, 0, sizeof(aw));
    aw.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR; aw.accelerationStructureCount = 1; aw.pAccelerationStructures = &tlas;
    VkDescriptorBufferInfo dbi; dbi.buffer = outBuf; dbi.offset = 0; dbi.range = 16;
    VkWriteDescriptorSet wds[2]; memset(wds, 0, sizeof(wds));
    wds[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; wds[0].pNext = &aw; wds[0].dstSet = ds; wds[0].dstBinding = 0; wds[0].descriptorCount = 1; wds[0].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    wds[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; wds[1].dstSet = ds; wds[1].dstBinding = 1; wds[1].descriptorCount = 1; wds[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; wds[1].pBufferInfo = &dbi;
    pUpdateDescriptorSets(dev, 2, wds, 0, NULL);

    /* record dispatch loop */
    pBeginCommandBuffer(cmd, &cbi);
    pCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    pCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
    for (int i = 0; i < iters; i++) pCmdDispatch(cmd, groups, 1, 1);
    VkMemoryBarrier mb2; memset(&mb2, 0, sizeof(mb2));
    mb2.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER; mb2.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT; mb2.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    pCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb2, 0, NULL, 0, NULL);
    VkBufferCopy region; region.srcOffset = 0; region.dstOffset = 0; region.size = 16;
    pCmdCopyBuffer(cmd, outBuf, stgBuf, 1, &region);
    pEndCommandBuffer(cmd);

    LARGE_INTEGER freq, t0, t1; QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&t0);
    vr = pQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
    if (vr == VK_SUCCESS) vr = pQueueWaitIdle(queue);
    QueryPerformanceCounter(&t1);
    double sec = (double)(t1.QuadPart - t0.QuadPart) / (double)freq.QuadPart;
    uint32_t res[4] = {0, 0, 0, 0};
    pMapMemory(dev, stgMem, 0, 16, 0, &p); memcpy(res, p, 16); pUnmapMemory(dev, stgMem);
    unsigned long long expected = (unsigned long long)iters * groups * 64ull * 64ull;
    printf("submit/wait result = %d\n", vr);
    printf("dispatch=%d x groups=%d (threads=%d), rays=%llu, hits=%u, total=%u, sum1000=%u\n",
           iters, groups, iters * groups * 64, expected, res[0], res[1], res[2]);
    printf("time=%.3f s  throughput=%.2f Mray/s  hitsOK=%s\n", sec, expected / sec / 1e6, (res[0] == res[1] && res[1] == (uint32_t)expected) ? "YES" : "NO");
    if (vr != VK_SUCCESS) { printf("DEVICE ERROR (%d)\n", vr); return 5; }
    return 0;
}
