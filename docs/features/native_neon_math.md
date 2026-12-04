# NEON và scalar

Nguồn: `app/src/main/cpp/common/neon_math.h`, `app/src/main/cpp/jni_bridge.cpp`, `app/src/main/cpp/tests/contract_smoke.cpp`. Với C++20, __ARM_NEON bật arm_neon.h và hasNeon. sumFour nhận con trỏ tới bốn float liên tiếp, dùng vld1q_f32 và cộng từng cặp. Nhánh scalar cộng hai cặp theo cùng thứ tự. JNI hiển thị hasNeon theo ABI của binary.

Khi có môi trường, đối chiếu ARM NEON ON trên arm64 và OFF trên x86_64. Host target contract_smoke kiểm tra tổng 1+2+3+4 bằng 10 trong nhánh được compiler chọn.
