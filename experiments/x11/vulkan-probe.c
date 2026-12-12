// SPDX-License-Identifier: GPL-3.0-only
// Test only the advertised CPU device + Xlib surface of our app's private
// Vulkan loader. Do not query or reconfigure the Android display driver.
#define VK_USE_PLATFORM_XLIB_KHR
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <X11/Xlib.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void check(int ok,const char* stage) {
    if(!ok) {
        fprintf(stderr,"VULKAN_FAIL %s\n",stage);
        exit(1);
    }
}
#define REQUIRE(call) do { VkResult result = (call); if(result!=VK_SUCCESS) { \
    fprintf(stderr,"VULKAN_FAIL %s code=%d\n",#call,result); exit(1); } } while(0)
#define VK_FN(fn) PFN_##fn fn=(PFN_##fn)proc(instance,#fn); check(fn!=NULL,#fn)

int main(int argc,char** argv) {
    check(getuid()>=10000 && getuid()<20000 && getuid()==geteuid(),"ordinary app required");
    check(argc==2 && argv[1][0]=='/' && getenv("VK_DRIVER_FILES"),"loader and ICD required");
    // Absolute path to our installed, read-only APK library. This process
    // has no internet permission or access to other applications' files.
    void* loader=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);
    if(!loader) { fprintf(stderr,"VULKAN_FAIL loader: %s\n",dlerror());return 1; }
    PFN_vkGetInstanceProcAddr proc=(PFN_vkGetInstanceProcAddr)dlsym(loader,"vkGetInstanceProcAddr");
    check(proc!=NULL,"vkGetInstanceProcAddr");
    VkInstance instance=VK_NULL_HANDLE;
    VK_FN(vkCreateInstance);
    const char* extensions[]={VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_XLIB_SURFACE_EXTENSION_NAME};
    VkApplicationInfo application={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName="Ayaori surface test",.apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo info={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo=&application,.enabledExtensionCount=2,.ppEnabledExtensionNames=extensions};
    REQUIRE(vkCreateInstance(&info,NULL,&instance));
    VK_FN(vkDestroyInstance);
    VK_FN(vkEnumeratePhysicalDevices);
    VK_FN(vkGetPhysicalDeviceProperties);
    VK_FN(vkGetPhysicalDeviceQueueFamilyProperties);
    VK_FN(vkCreateXlibSurfaceKHR);
    VK_FN(vkDestroySurfaceKHR);
    VK_FN(vkGetPhysicalDeviceSurfaceSupportKHR);
    VK_FN(vkGetPhysicalDeviceSurfaceFormatsKHR);
    VK_FN(vkEnumerateDeviceExtensionProperties);
    uint32_t count=0;
    REQUIRE(vkEnumeratePhysicalDevices(instance,&count,NULL));
    check(count==1,"one private device required");
    VkPhysicalDevice gpu;
    REQUIRE(vkEnumeratePhysicalDevices(instance,&count,&gpu));
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu,&props);
    check(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU && strstr(props.deviceName,"llvmpipe"),
          "Mesa lavapipe not selected");
    VkExtensionProperties ext[512];
    uint32_t n=512;
    REQUIRE(vkEnumerateDeviceExtensionProperties(gpu,NULL,&n,ext));
    int swapchain=0;
    for(uint32_t i=0;i<n;++i) {
        if(strcmp(ext[i].extensionName,VK_KHR_SWAPCHAIN_EXTENSION_NAME)==0) swapchain=1;
    }
    check(swapchain,"no swapchain extension");
    Display* dpy=XOpenDisplay(NULL);
    check(dpy!=NULL,"private X11 connection");
    Window w=XCreateSimpleWindow(dpy,DefaultRootWindow(dpy),0,0,80,80,0,0,0);
    XMapWindow(dpy,w);
    XSync(dpy,False);
    VkXlibSurfaceCreateInfoKHR surfaceInfo={.sType=VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR,
        .dpy=dpy,.window=w};
    VkSurfaceKHR surface;
    REQUIRE(vkCreateXlibSurfaceKHR(instance,&surfaceInfo,NULL,&surface));
    VkQueueFamilyProperties families[32];
    uint32_t queues=32;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&queues,families);
    int available=0;
    for(uint32_t q=0;q<queues;++q) {
        VkBool32 supported=VK_FALSE;
        REQUIRE(vkGetPhysicalDeviceSurfaceSupportKHR(gpu,q,surface,&supported));
        if((families[q].queueFlags&VK_QUEUE_GRAPHICS_BIT) && supported) available=1;
    }
    check(available,"no graphics queue supporting Xlib presentation");
    uint32_t formats=0;
    REQUIRE(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu,surface,&formats,NULL));
    check(formats>0,"no Xlib surface formats");
    printf("VULKAN_XLIB_OK uid=%u formats=%u device=%s\n",(unsigned)getuid(),formats,props.deviceName);
    vkDestroySurfaceKHR(instance,surface,NULL);
    XDestroyWindow(dpy,w);
    XCloseDisplay(dpy);
    vkDestroyInstance(instance,NULL);
    dlclose(loader);
    return 0;
}
