#include <archcompute/compute.hpp>
#ifdef ARCHCOMPUTE_VULKAN
#include <vulkan/vulkan.h>
#include "archcompute_vulkan_shader.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <mutex>
#include <stdexcept>

namespace archcompute {
namespace {
constexpr std::uint32_t group_size = 64;
constexpr auto operations = integer_ops & ~AC_OP_BIT(AC_SUM);

void check(VkResult result, const char* call) {
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(call) + ": Vulkan status " + std::to_string(result));
}

template<class T> T info(VkStructureType type) {
    T value{};
    value.sType = type;
    return value;
}

struct Instance {
    VkInstance handle{};
    Instance() {
        auto app = info<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
        app.pApplicationName = "ArchCompute";
        app.apiVersion = VK_API_VERSION_1_1;
        auto create = info<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
        create.pApplicationInfo = &app;
        const auto status = vkCreateInstance(&create, nullptr, &handle);
        if (status == VK_ERROR_INCOMPATIBLE_DRIVER) handle = VK_NULL_HANDLE;
        else check(status, "vkCreateInstance");
    }
    ~Instance() { if (handle) vkDestroyInstance(handle, nullptr); }
};

struct Buffer {
    VkDevice device{};
    VkBuffer handle{};
    VkDeviceMemory memory{};
    void* mapping{};
    explicit Buffer(VkDevice device) : device(device) {}
    ~Buffer() {
        if (mapping) vkUnmapMemory(device, memory);
        if (handle) vkDestroyBuffer(device, handle, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    void initialize(const VkPhysicalDeviceMemoryProperties& properties, VkDeviceSize bytes,
                    VkBufferUsageFlags usage, VkMemoryPropertyFlags flags) {
        auto buffer = info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        buffer.size = bytes;
        buffer.usage = usage;
        buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateBuffer(device, &buffer, nullptr, &handle), "vkCreateBuffer");
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, handle, &requirements);
        auto allocation = info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        allocation.allocationSize = requirements.size;
        for (std::uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
            if ((requirements.memoryTypeBits & (1u << i)) &&
                (properties.memoryTypes[i].propertyFlags & flags) == flags) {
                allocation.memoryTypeIndex = i;
                check(vkAllocateMemory(device, &allocation, nullptr, &memory), "vkAllocateMemory");
                check(vkBindBufferMemory(device, handle, memory, 0), "vkBindBufferMemory");
                if (flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
                    check(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &mapping), "vkMapMemory");
                return;
            }
        }
        throw std::runtime_error("Vulkan buffer has no compatible memory type");
    }
};

constexpr auto host_memory = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
constexpr auto transfer_usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;

class Device {
    std::shared_ptr<Instance> instance_;
    VkPhysicalDevice physical_;
    VkPhysicalDeviceMemoryProperties memory_;
    std::uint32_t family_;
    std::size_t max_words_;
    std::mutex mutex_;
    VkDevice device_{};
    VkQueue queue_{};
    VkCommandPool commands_{};
    VkCommandBuffer command_{};
    VkFence fence_{};
    VkDescriptorSetLayout descriptors_{};
    VkPipelineLayout layout_{};
    VkShaderModule shader_{};
    VkPipeline pipeline_{};
    VkDescriptorPool pool_{};
    VkDescriptorSet set_{};
    std::unique_ptr<Buffer> staging_, storage_;
    std::size_t cached_bytes_{};
    bool unusable_{};

    void initialize() {
        const float priority = 1;
        auto queue = info<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
        queue.queueFamilyIndex = family_;
        queue.queueCount = 1;
        queue.pQueuePriorities = &priority;
        auto create = info<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
        create.queueCreateInfoCount = 1;
        create.pQueueCreateInfos = &queue;
        check(vkCreateDevice(physical_, &create, nullptr, &device_), "vkCreateDevice");
        vkGetDeviceQueue(device_, family_, 0, &queue_);

        auto commands = info<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
        commands.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        commands.queueFamilyIndex = family_;
        check(vkCreateCommandPool(device_, &commands, nullptr, &commands_), "vkCreateCommandPool");
        auto command = info<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        command.commandPool = commands_;
        command.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        command.commandBufferCount = 1;
        check(vkAllocateCommandBuffers(device_, &command, &command_), "vkAllocateCommandBuffers");
        const auto fence = info<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
        check(vkCreateFence(device_, &fence, nullptr, &fence_), "vkCreateFence");

        const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                                   VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        auto descriptors = info<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
        descriptors.bindingCount = 1;
        descriptors.pBindings = &binding;
        check(vkCreateDescriptorSetLayout(device_, &descriptors, nullptr, &descriptors_), "vkCreateDescriptorSetLayout");
        const VkPushConstantRange parameters{VK_SHADER_STAGE_COMPUTE_BIT, 0, 2 * sizeof(std::uint32_t)};
        auto layout = info<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &descriptors_;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &parameters;
        check(vkCreatePipelineLayout(device_, &layout, nullptr, &layout_), "vkCreatePipelineLayout");

        auto shader = info<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        shader.codeSize = sizeof(archcompute_vulkan_words);
        shader.pCode = archcompute_vulkan_words;
        check(vkCreateShaderModule(device_, &shader, nullptr, &shader_), "vkCreateShaderModule");
        auto pipeline = info<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);
        pipeline.stage = info<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
        pipeline.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pipeline.stage.module = shader_;
        pipeline.stage.pName = "main";
        pipeline.layout = layout_;
        check(vkCreateComputePipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr, &pipeline_),
              "vkCreateComputePipelines");

        const VkDescriptorPoolSize storage{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
        auto pool = info<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
        pool.maxSets = 1;
        pool.poolSizeCount = 1;
        pool.pPoolSizes = &storage;
        check(vkCreateDescriptorPool(device_, &pool, nullptr, &pool_), "vkCreateDescriptorPool");
        auto set = info<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
        set.descriptorPool = pool_;
        set.descriptorSetCount = 1;
        set.pSetLayouts = &descriptors_;
        check(vkAllocateDescriptorSets(device_, &set, &set_), "vkAllocateDescriptorSets");
    }

    void reserve(std::size_t bytes) {
        if (bytes <= cached_bytes_) return;
        cached_bytes_ = 0;
        staging_.reset();
        storage_.reset();
        auto staging = std::make_unique<Buffer>(device_);
        auto storage = std::make_unique<Buffer>(device_);
        staging->initialize(memory_, bytes, transfer_usage, host_memory);
        storage->initialize(memory_, bytes, transfer_usage | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        const VkDescriptorBufferInfo buffer{storage->handle, 0, bytes};
        auto write = info<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
        write.dstSet = set_;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.pBufferInfo = &buffer;
        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
        staging_ = std::move(staging);
        storage_ = std::move(storage);
        cached_bytes_ = bytes;
    }

    void barrier(VkPipelineStageFlags source, VkAccessFlags writes,
                 VkPipelineStageFlags target, VkAccessFlags reads) {
        auto memory = info<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
        memory.srcAccessMask = writes;
        memory.dstAccessMask = reads;
        vkCmdPipelineBarrier(command_, source, target, 0, 1, &memory, 0, nullptr, 0, nullptr);
    }

public:
    Device(std::shared_ptr<Instance> instance, VkPhysicalDevice physical, VkPhysicalDeviceMemoryProperties memory,
           std::uint32_t family, std::size_t max_words)
        : instance_(std::move(instance)), physical_(physical), memory_(memory), family_(family), max_words_(max_words) {}

    ~Device() {
        if (!device_) return;
        if (unusable_) (void)vkDeviceWaitIdle(device_);
        storage_.reset();
        staging_.reset();
        vkDestroyDescriptorPool(device_, pool_, nullptr);
        vkDestroyPipeline(device_, pipeline_, nullptr);
        vkDestroyShaderModule(device_, shader_, nullptr);
        vkDestroyPipelineLayout(device_, layout_, nullptr);
        vkDestroyDescriptorSetLayout(device_, descriptors_, nullptr);
        vkDestroyFence(device_, fence_, nullptr);
        vkDestroyCommandPool(device_, commands_, nullptr);
        vkDestroyDevice(device_, nullptr);
    }

    void execute(Type type, Op op, std::span<const Word> a, std::span<const Word> b, std::span<Word> out) {
        if (type != AC_U32 || !valid_operation(type, op) || op == AC_SUM ||
            a.empty() || a.size() > max_words_ || b.size() != a.size() || out.size() != a.size())
            throw std::invalid_argument("invalid Vulkan dispatch");
        std::lock_guard lock(mutex_);
        if (unusable_) throw std::runtime_error("Vulkan provider unavailable after a device error");
        if (!device_) {
            try { initialize(); }
            catch (...) { unusable_ = true; throw; }
        }
        const auto bytes = a.size_bytes();
        reserve(3 * bytes);
        auto* host = static_cast<std::byte*>(staging_->mapping);
        std::memcpy(host, a.data(), bytes);
        std::memcpy(host + bytes, b.data(), bytes);
        check(vkResetCommandBuffer(command_, 0), "vkResetCommandBuffer");
        auto begin = info<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(command_, &begin), "vkBeginCommandBuffer");
        const VkBufferCopy upload{0, 0, 2 * bytes};
        vkCmdCopyBuffer(command_, staging_->handle, storage_->handle, 1, &upload);
        barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
        vkCmdBindPipeline(command_, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
        vkCmdBindDescriptorSets(command_, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 1, &set_, 0, nullptr);
        const std::uint32_t parameters[]{static_cast<std::uint32_t>(a.size()), static_cast<std::uint32_t>(op)};
        vkCmdPushConstants(command_, layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(parameters), parameters);
        vkCmdDispatch(command_, (parameters[0] + group_size - 1) / group_size, 1, 1);
        barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        const VkBufferCopy download{2 * bytes, 2 * bytes, bytes};
        vkCmdCopyBuffer(command_, storage_->handle, staging_->handle, 1, &download);
        barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
        check(vkEndCommandBuffer(command_), "vkEndCommandBuffer");
        check(vkResetFences(device_, 1, &fence_), "vkResetFences");
        auto submit = info<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &command_;
        unusable_ = true;
        check(vkQueueSubmit(queue_, 1, &submit, fence_), "vkQueueSubmit");
        check(vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX), "vkWaitForFences");
        unusable_ = false;
        std::memcpy(out.data(), host + 2 * bytes, bytes);
    }
};

std::string device_id(const VkPhysicalDeviceIDProperties& ids) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string id = "vulkan.";
    for (auto byte : ids.deviceUUID) {
        id += hex[byte >> 4];
        id += hex[byte & 15];
    }
    return id;
}
}

bool vulkan_available() noexcept { return true; }

std::vector<Provider> vulkan_devices() {
    if constexpr (std::endian::native != std::endian::little) return {};
    auto instance = std::make_shared<Instance>();
    if (!instance->handle) return {};
    std::uint32_t count = 0;
    check(vkEnumeratePhysicalDevices(instance->handle, &count, nullptr), "vkEnumeratePhysicalDevices count");
    if (!count) return {};
    if (count > 32) throw std::runtime_error("Vulkan device limit");
    std::vector<VkPhysicalDevice> devices(count);
    check(vkEnumeratePhysicalDevices(instance->handle, &count, devices.data()), "vkEnumeratePhysicalDevices");
    devices.resize(count);
    std::vector<Provider> providers;
    for (auto physical : devices) {
        VkPhysicalDeviceProperties legacy{};
        vkGetPhysicalDeviceProperties(physical, &legacy);
        if (legacy.apiVersion < VK_API_VERSION_1_1) continue;
        auto ids = info<VkPhysicalDeviceIDProperties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES);
        auto props = info<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
        props.pNext = &ids;
        vkGetPhysicalDeviceProperties2(physical, &props);
        const auto& limits = props.properties.limits;
        if (limits.maxComputeWorkGroupInvocations < group_size || limits.maxComputeWorkGroupSize[0] < group_size)
            continue;

        std::uint32_t families = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, nullptr);
        std::vector<VkQueueFamilyProperties> queues(families);
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, queues.data());
        queues.resize(families);
        const auto compute = std::find_if(queues.begin(), queues.end(), [](const auto& queue) {
            return queue.queueCount && (queue.queueFlags & VK_QUEUE_COMPUTE_BIT);
        });
        if (compute == queues.end()) continue;

        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        VkDeviceSize device_heap = 0, host_heap = 0;
        for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
            const auto& type = memory.memoryTypes[i];
            const auto size = memory.memoryHeaps[type.heapIndex].size;
            if (type.propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) device_heap = std::max(device_heap, size);
            if ((type.propertyFlags & host_memory) == host_memory) host_heap = std::max(host_heap, size);
        }
        constexpr auto bytes_per_lane = 3 * sizeof(Word);
        const auto words = std::min<std::uint64_t>({1u << 20, limits.maxStorageBufferRange / bytes_per_lane,
            std::uint64_t{limits.maxComputeWorkGroupCount[0]} * group_size,
            std::min(device_heap, host_heap) / (2 * bytes_per_lane)});
        if (!words) continue;

        Resource resource;
        resource.id = device_id(ids);
        if (std::any_of(providers.begin(), providers.end(), [&](const auto& provider) {
            return provider.resource.id == resource.id;
        })) continue;
        const auto kind = props.properties.deviceType;
        const bool gpu = kind == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU || kind == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
        resource.domain = kind == VK_PHYSICAL_DEVICE_TYPE_CPU ? "host.cpu" : resource.id;
        if (gpu) resource.domain = "gpu." + resource.id.substr(sizeof("vulkan.") - 1);
        resource.kind = gpu ? AC_GPU : AC_VIRTUAL;
        resource.access = gpu ? AC_RUNTIME : AC_SIMULATED;
        resource.label = props.properties.deviceName;
        resource.op_mask = operations;
        resource.max_words = words;
        resource.memory_bytes = words * bytes_per_lane;
        resource.latency_ns = 60000;
        resource.ns_per_word = 1;
        resource.transfer_ns_per_word = 3;
        validate_resource(resource);
        auto device = std::make_shared<Device>(instance, physical, memory,
            static_cast<std::uint32_t>(compute - queues.begin()), static_cast<std::size_t>(words));
        providers.push_back({std::move(resource), [device](Type type, Op op, auto a, auto b, auto out) {
            device->execute(type, op, a, b, out);
        }});
    }
    return providers;
}
}
#else
namespace archcompute {
bool vulkan_available() noexcept { return false; }
std::vector<Provider> vulkan_devices() { return {}; }
}
#endif
