# Shader preview GLES 3.0

Nguồn gồm `gl/shaders.h`, `gl/renderer_policy.h` và `egl/render_thread.cpp` trong `app/src/main/cpp`. Vertex dùng gl_VertexID tạo một tam giác phủ viewport. Renderer căn giữa viewport theo tỷ lệ 4:3, 16:9 hoặc 1:1 và đổi chiều tỷ lệ khi surface dọc. Độ dài hai cột XY của ma trận SurfaceTexture trong đơn vị pixel nguồn xác định tỷ lệ nguồn sau transform. Center crop thu trục dư quanh 0.5, mirror đổi dấu scale X, rồi vertex nhân ma trận NDK. Vùng ngoài viewport được clear đen.

Fragment ghép previewHeader, colorCore và previewMain. Header dùng GLSL ES 3.00, external_essl3, highp float/int và mediump sampler3D. Một lần draw thực hiện các bước sau.

1. Sample RGB từ external OES. Áp gain exp2(EV) và bù nhiệt độ R/B ±12% ở biên thanh kéo chuẩn hóa.
2. Dùng highlights/shadows từ header khi có bit TONE_APPROX. Mặt nạ luminance và luminance nghịch đảo mũ 2.2, hệ số 4×color×(1−color) làm giảm tác động sát hai đầu dải.
3. Clamp màu, tra LUT tại `(color*32.0+0.5)/33.0`, trộn tuyến tính theo intensity. Intensity cũng giảm dần tone, vignette và grain. Before đặt cả EV, WB và intensity về 0. Identity vẫn cho phép chỉnh EV/WB.

   Khi Camera2 cung cấp rotation, RenderThread lấy biên crop từ ma trận NDK, dựng phép quay sensor → display tường minh và áp mirror một lần. Nhánh producer thông thường tiếp tục dùng toàn bộ ma trận NDK.
4. Vignette lấy bán kính trong tọa độ đã bù aspect, chia theo khoảng cách tới góc. Midpoint giới hạn dưới 1 trước smoothstep. Amount âm kéo về đen, dương kéo về trắng.
5. Grain dùng hash nguyên 32 bit của ô pixel và seed frame. Grain size điều khiển kích thước ô, luminance làm giảm hạt ở vùng tối/sáng. Redraw cùng frame giữ seed.
6. Hai mẫu hash khác seed cộng lại trừ 1, chia 255 tạo dither tam giác biên ±1 LSB. Clamp lần cuối và ghi alpha 1 vào RGBA8. GL_DITHER bị tắt để tránh thêm dither của driver.

Phần 5 dùng lại nguyên chuỗi colorCore và hàm grade(rgb, uv, pixel). CaptureVertex truyền UV toàn ảnh theo offset/scale của tile. CaptureMain quay tọa độ lấy mẫu về sensor; pixel FBO dòng 0 là hàng trên của JPEG. Adapter cung cấp RGB cùng không gian màu, tọa độ chuẩn hóa và pixel cục bộ của output, cùng LUT, uniforms và seed. Ảnh khác độ phân giải có lưới hạt và dither theo pixel của chính ảnh đó.

Sau swap thành công, RenderThread công bố viewport và sáu hệ số affine từ chính uCrop/uTexMatrix của frame đó. CameraThread đọc snapshot atomic qua nativeRendererFocusUv, rồi CameraMath.meterSensor đổi UV thành tọa độ cropRegion. Việc lấy nét vì thế dùng cả phần crop hợp lệ mà SurfaceTexture cung cấp.

## Kiểm tra

Host test renderer_policy đối chiếu crop và mirror. Trên Adreno/Mali, compile/link shader rồi đưa ramp xám, lưới vuông, các trục RGB và ảnh đen vào input. Đối chiếu hướng, tâm crop, intensity 0/1, midpoint 1, grain với cùng seed và banding trên ramp. Dùng GPU profiler đo thời gian GPU của draw 1080p. Đối chiếu preview/capture thực tế ở cả đường EGLImage và planes.
