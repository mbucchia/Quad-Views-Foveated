// MIT License
//
// Copyright(c) 2022-2026 Matthieu Bucchianeri
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this softwareand associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright noticeand this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once

namespace openxr_api_layer::vulkan {

    // Append and initialize the required extensions and features for NVRHI.

    struct RequiredFeatures {
        VkPhysicalDeviceTimelineSemaphoreFeatures timelineSemaphore{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES, nullptr, VK_TRUE};
        VkPhysicalDeviceSynchronization2Features synchronization2{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES, nullptr, VK_TRUE};
        VkPhysicalDeviceDynamicRenderingFeatures dynamicRendering{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES, nullptr, VK_TRUE};
    };

    // The extensions (and their dependencies) that provide these features _before_ Vulkan 1.3.
    inline constexpr const char* RequiredDeviceExtensions[] = {VK_KHR_MAINTENANCE_1_EXTENSION_NAME,
                                                               VK_KHR_MAINTENANCE_2_EXTENSION_NAME,
                                                               VK_KHR_MULTIVIEW_EXTENSION_NAME,
                                                               VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME,
                                                               VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME,
                                                               VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME,
                                                               VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME,
                                                               VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME};

    // Array-based flavor.
    inline void addExtension(std::vector<const char*>& extensions, const char* name) {
        if (std::find_if(extensions.cbegin(), extensions.cend(), [&](const char* extension) {
                return std::string_view(extension) == name;
            }) == extensions.cend()) {
            extensions.push_back(name);
        }
    }

    // String-based flavor.
    inline void appendExtensions(std::string& list, const std::vector<const char*>& extensions) {
        for (const char* extension : extensions) {
            if ((" " + list + " ").find(" " + std::string(extension) + " ") == std::string::npos) {
                list += (list.empty() ? "" : " ") + std::string(extension);
            }
        }
    }

    class DeviceCreateInfo {
      public:
        DeviceCreateInfo(const VkDeviceCreateInfo& createInfo, const std::set<std::string>& supportedExtensions)
            : m_createInfo(createInfo),
              m_extensions(createInfo.ppEnabledExtensionNames,
                           createInfo.ppEnabledExtensionNames + createInfo.enabledExtensionCount) {
            for (const char* extension : RequiredDeviceExtensions) {
                if (supportedExtensions.count(extension)) {
                    addExtension(m_extensions, extension);
                }
            }

            m_createInfo.enabledExtensionCount = (uint32_t)m_extensions.size();
            m_createInfo.ppEnabledExtensionNames = m_extensions.data();

            // A structure cannot appear twice in the chain: use the application's structures when there are any.
            VkBool32* timelineSemaphore = nullptr;
            VkBool32* synchronization2 = nullptr;
            VkBool32* dynamicRendering = nullptr;
            for (auto entry = reinterpret_cast<VkBaseOutStructure*>(const_cast<void*>(createInfo.pNext)); entry;
                 entry = entry->pNext) {
                switch (entry->sType) {
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES:
                    timelineSemaphore = &reinterpret_cast<VkPhysicalDeviceVulkan12Features*>(entry)->timelineSemaphore;
                    break;
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES:
                    synchronization2 = &reinterpret_cast<VkPhysicalDeviceVulkan13Features*>(entry)->synchronization2;
                    dynamicRendering = &reinterpret_cast<VkPhysicalDeviceVulkan13Features*>(entry)->dynamicRendering;
                    break;
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES:
                    timelineSemaphore =
                        &reinterpret_cast<VkPhysicalDeviceTimelineSemaphoreFeatures*>(entry)->timelineSemaphore;
                    break;
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES:
                    synchronization2 =
                        &reinterpret_cast<VkPhysicalDeviceSynchronization2Features*>(entry)->synchronization2;
                    break;
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES:
                    dynamicRendering =
                        &reinterpret_cast<VkPhysicalDeviceDynamicRenderingFeatures*>(entry)->dynamicRendering;
                    break;
                default:
                    break;
                }
            }
            enable(timelineSemaphore, m_features.timelineSemaphore);
            enable(synchronization2, m_features.synchronization2);
            enable(dynamicRendering, m_features.dynamicRendering);
        }

        ~DeviceCreateInfo() {
            for (VkBool32* feature : m_modifiedFeatures) {
                *feature = VK_FALSE;
            }
        }

        DeviceCreateInfo(const DeviceCreateInfo&) = delete;
        DeviceCreateInfo& operator=(const DeviceCreateInfo&) = delete;

        const VkDeviceCreateInfo* get() const {
            return &m_createInfo;
        }

      private:
        template <typename T>
        void enable(VkBool32* applicationFeature, T& ownFeature) {
            if (!applicationFeature) {
                ownFeature.pNext = const_cast<void*>(m_createInfo.pNext);
                m_createInfo.pNext = &ownFeature;
            } else if (!*applicationFeature) {
                // The application's structure is restored in the destructor.
                *applicationFeature = VK_TRUE;
                m_modifiedFeatures.push_back(applicationFeature);
            }
        }

        VkDeviceCreateInfo m_createInfo;
        std::vector<const char*> m_extensions;
        RequiredFeatures m_features;
        std::vector<VkBool32*> m_modifiedFeatures;
    };

    inline bool supportsRequiredFeatures(VkInstance instance,
                                         PFN_vkGetInstanceProcAddr getInstanceProcAddr,
                                         VkPhysicalDevice physicalDevice) {
        auto getPhysicalDeviceFeatures2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(
            getInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures2"));
        if (!getPhysicalDeviceFeatures2) {
            getPhysicalDeviceFeatures2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(
                getInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures2KHR"));
        }

        if (!getPhysicalDeviceFeatures2) {
            return false;
        }

        RequiredFeatures supported;
        supported.timelineSemaphore.timelineSemaphore = VK_FALSE;
        supported.synchronization2.synchronization2 = VK_FALSE;
        supported.dynamicRendering.dynamicRendering = VK_FALSE;
        supported.timelineSemaphore.pNext = &supported.synchronization2;
        supported.synchronization2.pNext = &supported.dynamicRendering;
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &supported.timelineSemaphore};
        getPhysicalDeviceFeatures2(physicalDevice, &features);
        return supported.timelineSemaphore.timelineSemaphore && supported.synchronization2.synchronization2 &&
               supported.dynamicRendering.dynamicRendering;
    }

    inline std::set<std::string> getSupportedExtensions(VkInstance instance,
                                                        PFN_vkGetInstanceProcAddr getInstanceProcAddr,
                                                        VkPhysicalDevice physicalDevice) {
        const auto enumerateDeviceExtensionProperties = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(
            getInstanceProcAddr(instance, "vkEnumerateDeviceExtensionProperties"));
        uint32_t count = 0;
        if (!enumerateDeviceExtensionProperties ||
            enumerateDeviceExtensionProperties(physicalDevice, nullptr, &count, nullptr) != VK_SUCCESS) {
            return {};
        }

        std::vector<VkExtensionProperties> properties(count);
        if (enumerateDeviceExtensionProperties(physicalDevice, nullptr, &count, properties.data()) != VK_SUCCESS) {
            return {};
        }

        std::set<std::string> extensions;
        for (uint32_t i = 0; i < count; i++) {
            extensions.insert(properties[i].extensionName);
        }

        return extensions;
    }

    inline PFN_vkGetInstanceProcAddr getLoaderInstanceProcAddr() {
        // With XR_KHR_vulkan_enable, the application does not give us its vkGetInstanceProcAddr().
        const HMODULE loader = GetModuleHandleW(L"vulkan-1.dll");
        return loader ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(loader, "vkGetInstanceProcAddr"))
                      : nullptr;
    }

} // namespace openxr_api_layer::vulkan
