LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := minebloco
AML_SRC := $(filter-out %config.cpp,$(wildcard $(LOCAL_PATH)/aml/mod/*.cpp))
LOCAL_SRC_FILES := main.cpp $(AML_SRC:$(LOCAL_PATH)/%=%)
LOCAL_C_INCLUDES := $(LOCAL_PATH)/aml
LOCAL_CPPFLAGS := -std=c++17 -O2
LOCAL_LDLIBS := -llog
include $(BUILD_SHARED_LIBRARY)
