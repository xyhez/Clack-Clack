use crate::contract::HitRegion;
use gtk::prelude::*;
use tauri::WebviewWindow;

/// 用 GTK input shape 把窗口可点击区域限制为前端上报的命中区。
/// 坐标系：前端 CSS 像素（窗口内），需按 scale 转成 GdkWindow 物理像素。
pub fn apply_hit_regions(
    window: &WebviewWindow,
    regions: &[HitRegion],
    scale: f64,
) -> Result<(), String> {
    let gtk_window = window.gtk_window().map_err(|error| error.to_string())?;
    let Some(gdk_window) = gtk_window.window() else {
        return Err("主窗口尚未创建 GdkWindow".into());
    };
    let gdk_width = gdk_window.width();
    let gdk_scale = if gdk_width > 0 {
        gdk_width as f64 / 564.0
    } else {
        scale
    };
    log::trace!(
        "命中区 shape: gdk={}x{} gdk_scale={:.3} regions={}",
        gdk_width,
        gdk_window.height(),
        gdk_scale,
        regions.len()
    );
    let shape = cairo::Region::create();
    for region in regions {
        add_region(&shape, region, gdk_scale)?;
    }
    gdk_window.input_shape_combine_region(&shape, 0, 0);
    Ok(())
}

fn add_region(
    shape: &cairo::Region,
    region: &HitRegion,
    scale: f64,
) -> Result<(), String> {
    if region.kind == "ellipse" {
        // GTK input shape 只支持矩形；用横向条带近似椭圆。
        const STRIPS: usize = 12;
        let radius_x = region.width / 2.0;
        let radius_y = region.height / 2.0;
        let center_x = region.x + radius_x;
        let center_y = region.y + radius_y;
        for index in 0..STRIPS {
            let t0 = index as f64 / STRIPS as f64 * 2.0 - 1.0;
            let t1 = (index + 1) as f64 / STRIPS as f64 * 2.0 - 1.0;
            let mid = (t0 + t1) / 2.0;
            let half_width = radius_x * (1.0 - mid * mid).max(0.0).sqrt();
            if half_width <= 0.0 {
                continue;
            }
            let y0 = center_y + radius_y * t0.min(t1);
            let y1 = center_y + radius_y * t0.max(t1);
            union_rect(
                shape,
                center_x - half_width,
                y0,
                half_width * 2.0,
                y1 - y0,
                scale,
            )?;
        }
    } else {
        union_rect(shape, region.x, region.y, region.width, region.height, scale)?;
    }
    Ok(())
}

fn union_rect(
    shape: &cairo::Region,
    x: f64,
    y: f64,
    width: f64,
    height: f64,
    scale: f64,
) -> Result<(), String> {
    if width <= 0.0 || height <= 0.0 {
        return Ok(());
    }
    let scale = if scale > 0.0 { scale } else { 1.0 };
    let left = (x * scale).floor() as i32;
    let top = (y * scale).floor() as i32;
    let right = ((x + width) * scale).ceil() as i32;
    let bottom = ((y + height) * scale).ceil() as i32;
    let rectangle = cairo::RectangleInt::new(left, top, (right - left).max(1), (bottom - top).max(1));
    shape
        .union_rectangle(&rectangle)
        .map_err(|error| error.to_string())
}
