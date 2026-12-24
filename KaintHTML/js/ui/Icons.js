// Iconos de Kaint: los PNG de la interfaz (assets/icons, la misma tabla que src/app/PngIcons.cpp)
// y los dibujados por código (src/app/PdnIcons.cpp e Icons.cpp): las herramientas (las que llevan
// los colores activos, la mano y las demás con sus dibujos de siempre) y las formas. Los dibujados
// se vuelven a pintar al cambiar de tema o de colores.
import { IconPacks } from "../IconPacks.js";
import { patternBit } from "../core/FillPattern.js";
import { CustomShapes, fittedPath, tracePath } from "../core/CustomShapes.js";
import { Settings } from "../Settings.js";

// Nombre de los PNG de las herramientas (y de los botones dibujados de la barra) en los paquetes
// de iconos de paint.js: si el activo trae uno, sustituye al dibujo de Kaint en el botón y en el
// cursor.
const toolFiles = {
    "toolbar-cut": "menu_edit_cut_icon", "toolbar-copy": "menu_edit_copy_icon", "toolbar-paste": "menu_edit_paste_icon",
    "toolbar-crop": "menu_image_crop_icon", "toolbar-deselect": "menu_edit_deselect_icon",
    rectangleselect: "rectangle_select_tool_icon", ellipseselect: "ellipse_select_tool_icon",
    lassoselect: "lasso_select_tool_icon", magicwand: "magic_wand_tool_icon", moveselectedpixels: "move_tool_icon",
    moveselection: "move_selection_tool_icon", zoom: "zoom_tool_icon", eraser: "eraser_tool_icon",
    pencil: "pencil_tool_icon", colorpicker: "color_picker_tool_icon", clonestamp: "clone_stamp_tool_icon",
    text: "text_tool_icon", linecurve: "line_tool_icon", shapes: "shapes_tool_icon",
    paintbrush: "paint_brush_tool_icon", paintbucket: "paint_bucket_icon", recolor: "recoloring_tool_icon",
    gradient: "gradient_tool_icon", pan: "pan_tool_icon",
};

const files = {
    "document-new": "menu_file_new_icon", "document-open": "menu_file_open_icon", "document-save": "menu_file_save_icon",
    "document-save-as": "menu_file_save_as_icon", "document-save-all": "menu_file_save_all_icon",
    "document-print": "menu_file_print_icon", "document-close": "menu_file_close_icon", "application-exit": "menu_file_exit_icon",
    "edit-undo": "menu_edit_undo_icon", "edit-redo": "menu_edit_redo_icon", "edit-cut": "menu_edit_cut_icon",
    "edit-copy": "menu_edit_copy_icon", "edit-copy-merged": "menu_edit_copy_merged_icon",
    "edit-copy-selection": "menu_edit_copy_selection_icon", "edit-copy-path": "menu_tab_copy_path_icon",
    "edit-paste": "menu_edit_paste_icon", "edit-paste-new-layer": "menu_edit_paste_in_to_new_layer_icon",
    "edit-paste-new-image": "menu_edit_paste_in_to_new_image_icon", "edit-paste-selection": "menu_edit_paste_selection_replace_icon",
    "edit-erase-selection": "menu_edit_erase_selection_icon", "edit-fill-selection": "menu_edit_fill_selection_icon",
    "edit-select-invert": "menu_edit_invert_selection_icon", "edit-select-all": "menu_edit_select_all_icon",
    "edit-select-none": "menu_edit_deselect_icon", "edit-delete": "trash_can", "edit-reset": "reset_icon",
    "zoom-in": "menu_view_zoom_in_icon", "zoom-out": "menu_view_zoom_out_icon", "zoom-fit-best": "menu_view_zoom_to_window_icon",
    "zoom-select": "menu_view_zoom_to_selection_icon", "zoom-original": "menu_view_actual_size_icon",
    "view-grid": "menu_view_grid_icon", measure: "menu_view_rulers_icon",
    "transform-crop": "menu_image_crop_icon", "transform-scale": "menu_image_resize_icon",
    "transform-crop-and-resize": "menu_image_canvas_size_icon", "object-flip-horizontal": "menu_image_flip_horizontal_icon",
    "object-flip-vertical": "menu_image_flip_vertical_icon", "object-rotate-right": "menu_image_rotate90_c_w_icon",
    "object-rotate-left": "menu_image_rotate90_c_c_w_icon", "image-rotate-180": "menu_image_rotate180_icon",
    "image-flatten": "menu_image_flatten_icon", "color-profile": "menu_image_color_profile_icon",
    "layer-new": "menu_layers_add_new_layer_icon", "layer-delete": "menu_layers_delete_layer_icon",
    "layer-duplicate": "menu_layers_duplicate_layer_icon", "layer-merge-down": "menu_layers_merge_layer_down_icon",
    "layer-visible-on": "menu_layers_toggle_layer_visibility_icon", "layer-import": "menu_layers_import_from_file_icon",
    "layer-flip-horizontal": "menu_layers_flip_horizontal_icon", "layer-flip-vertical": "menu_layers_flip_vertical_icon",
    "layer-rotate-180": "menu_layers_rotate180_icon", "layer-rotate-zoom": "menu_layers_rotate_zoom_icon",
    "layer-go-top": "menu_layers_go_to_top_layer_icon", "layer-go-up": "menu_layers_go_to_layer_above_icon",
    "layer-go-down": "menu_layers_go_to_layer_below_icon", "layer-go-bottom": "menu_layers_go_to_bottom_layer_icon",
    "layer-top": "menu_layers_move_layer_to_top_icon", "layer-raise": "menu_layers_move_layer_up_icon",
    "layer-lower": "menu_layers_move_layer_down_icon", "layer-bottom": "menu_layers_move_layer_to_bottom_icon",
    "layer-properties": "menu_layers_layer_properties_icon",
    "window-tools": "settings_tools_16", "window-history": "menu_window_history_icon", "window-layers": "menu_window_layers_icon",
    "window-colors": "menu_window_colors_icon", configure: "menu_utilities_settings_icon", plugins: "menu_help_plugins_icon",
    "help-contents": "menu_help_icon", "help-about": "menu_help_about_icon", "help-website": "menu_help_pdn_website_icon",
    "face-smile": "face-smile.svg", "help-feedback": "menu_help_send_feedback_icon",
    "help-docs": "menu_help_help_topics_icon", "help-forum": "menu_help_forum_icon", "help-tutorials": "menu_help_tutorials_icon",
    "settings-interface": "settings_u_i_24", "settings-canvas": "settings_canvas_24", "settings-tools": "settings_tools_24",
    "settings-diagnostics": "settings_diagnostics_24", "settings-tablet": "settings_pen_and_tablet_24",
    "settings-plugins": "settings_plugins_24", "settings-performance": "settings_graphics_24", "settings-updates": "settings_updates_24",
    // Los de Breeze que usa Kaint de escritorio en las mismas páginas (iguales en todos los sistemas).
    "settings-icon-packs": "preferences-desktop-icons.svg", "settings-fonts": "preferences-desktop-font.svg",
    "settings-keyboard": "preferences-desktop-keyboard-shortcut.svg",
    "status-selection": "selection_icon", "status-cursor": "cursor_x_y_icon", palette: "swatch_icon", "color-swap": "swap_icon",
    "dialog-warning": "warning_icon", "dialog-cancel": "cancel_icon", "dialog-ok-apply": "tool_strip_checked",
    "image-list-menu": "tool_bar_image_list_menu_open_button", "anchor": "anchor_chooser_control_anchor_image",
    "selection-replace": "enum_selection_combine_mode_replace", "selection-union": "enum_selection_combine_mode_union",
    "selection-exclude": "enum_selection_combine_mode_exclude", "selection-intersect": "enum_selection_combine_mode_intersect",
    "selection-xor": "enum_selection_combine_mode_xor",
    "effect-addnoise": "add_noise_effect", "effect-autolevel": "auto_level", "effect-blackwhite": "black_and_white_icon",
    "effect-bokeh": "bokeh_effect_icon", "effect-brightness": "brightness_and_contrast_adjustment",
    "effect-bulge": "bulge_effect", "effect-clouds": "clouds_effect", "effect-crystalize": "crystalize_effect_icon",
    "effect-curves": "curves_effect", "effect-dents": "dents_effect_icon", "effect-dropshadow": "drop_shadow_effect",
    "effect-edgedetect": "edge_detect_effect", "effect-emboss": "emboss_effect", "effect-exposure": "exposure_effect",
    "effect-fragment": "fragment_effect_icon", "effect-frostedglass": "frosted_glass_effect",
    "effect-gaussianblur": "blur_effect", "effect-glow": "glow_effect", "effect-highlightsshadows": "highlights_and_shadows_effect",
    "effect-huesat": "hue_and_saturation_adjustment", "effect-inksketch": "ink_sketch_effect_icon",
    "effect-invert": "invert_colors_effect", "effect-invertalpha": "invert_alpha_effect",
    "effect-julia": "julia_fractal_effect_icon", "effect-levels": "levels_effect",
    "effect-mandelbrot": "mandelbrot_fractal_effect_icon", "effect-median": "median_effect_icon",
    "effect-morphology": "morphology_effect_icon", "effect-motionblur": "motion_blur_effect",
    "effect-oilpainting": "oil_painting_effect", "effect-outline": "outline_effect_icon", "effect-outlineobject": "outline_object_effect",
    "effect-pencilsketch": "pencil_sketch_effect_icon", "effect-pixelate": "pixelate_effect",
    "effect-polarinversion": "polar_inversion_effect", "effect-posterize": "posterize_effect_icon", "effect-quantize": "quantize_effect_icon",
    "effect-radialblur": "radial_blur_effect", "effect-redeye": "red_eye_remove_effect",
    "effect-reducenoise": "reduce_noise_effect", "effect-relief": "relief_effect", "effect-rotatezoom": "menu_layers_rotate_zoom_icon",
    "effect-sepia": "sepia_effect",
    "effect-sharpen": "sharpen_effect", "effect-sketchblur": "sketch_blur_effect_icon", "effect-softenportrait": "soften_portrait_effect_icon",
    "effect-squareblur": "square_blur_effect", "effect-straighten": "straighten_effect", "effect-surfaceblur": "surface_blur_effect_icon",
    "effect-temperature": "temperature_and_tint_effect", "effect-tilereflection": "tile_effect",
    "effect-turbulence": "turbulence_effect_icon", "effect-twist": "twist_effect", "effect-vignette": "vignette_effect_icon",
    "effect-zoomblur": "zoom_blur_effect",
};

// Opciones de la barra de herramientas con PNG de paint.js (como Icons.cpp); las formas se
// dibujan.
const optionFiles = {
    "opt-gradient:linear": "enum_gradient_type_linear_clamped", "opt-gradient:reflected": "enum_gradient_type_linear_reflected",
    "opt-gradient:diamond": "enum_gradient_type_linear_diamond", "opt-gradient:radial": "enum_gradient_type_radial",
    "opt-gradient:conical": "enum_gradient_type_conical", "opt-gradient:spiralcw": "enum_gradient_type_spiral",
    "opt-gradient:spiralccw": "enum_gradient_type_spiral_counter_clockwise",
    "opt-tolalpha:0": "enum_tolerance_alpha_mode_premultiplied", "opt-tolalpha:1": "enum_tolerance_alpha_mode_straight",
    "opt-gamma:1": "enum_tool_gamma_mode_linear", "opt-gamma:0": "enum_tool_gamma_mode_companded",
    "opt-fontmetric:points": "enum_font_size_metric_points", "opt-fontmetric:fixed96": "enum_font_size_metric_fixed96_dpi",
    "opt-style:outline": "enum_shape_draw_type_outline_dark", "opt-style:fill": "enum_shape_draw_type_interior",
    "opt-style:both": "enum_shape_draw_type_both_dark",
    "opt-curve:straight": "enum_curve_type_straight", "opt-curve:spline": "enum_curve_type_spline",
    "opt-curve:bezier": "enum_curve_type_bezier",
    "opt-aa:1": "anti_aliasing_true", "opt-aa:0": "anti_aliasing_false",
    "opt-selquality:0": "enum_selection_rendering_quality_aliased",
    "opt-selquality:1": "enum_selection_rendering_quality_high_quality_antialiased",
    "opt-selmode:replace": "enum_selection_combine_mode_replace", "opt-selmode:union": "enum_selection_combine_mode_union",
    "opt-selmode:exclude": "enum_selection_combine_mode_exclude", "opt-selmode:intersect": "enum_selection_combine_mode_intersect",
    "opt-selmode:xor": "enum_selection_combine_mode_xor",
    "opt-dash:solid": "enum_dash_style_solid", "opt-dash:dash": "enum_dash_style_dash", "opt-dash:dot": "enum_dash_style_dot",
    "opt-dash:dashdot": "enum_dash_style_dash_dot", "opt-dash:dashdotdot": "enum_dash_style_dash_dot_dot",
    "opt-flood:0": "enum_flood_mode_local", "opt-flood:1": "enum_flood_mode_global",
    "opt-rectmode:normal": "enum_selection_draw_mode_normal", "opt-rectmode:ratio": "enum_selection_draw_mode_fixed_ratio",
    "opt-rectmode:size": "enum_selection_draw_mode_fixed_size",
    "opt-stepper:plus": "plus_button_icon", "opt-stepper:minus": "minus_button_icon", "opt-blend": "alpha_blending_true",
    "opt-align:left": "enum_text_alignment_left", "opt-align:center": "enum_text_alignment_center",
    "opt-align:right": "enum_text_alignment_right",
    "opt-sample:1": "enum_pixel_sample_mode_point_sample",
    "opt-smoothing:1": "enum_input_path_smoothing_enabled", "opt-smoothing:0": "enum_input_path_smoothing_disabled",
    "opt-pressure:1": "tool_config_strip_brush_enable_pressure_sensitivity_true",
    "opt-pressure:0": "tool_config_strip_brush_enable_pressure_sensitivity_false",
    "opt-pressure": "tool_config_strip_brush_enable_pressure_sensitivity_true",
    "opt-recolor:once": "enum_recolor_tool_sampling_mode_once",
    "opt-recolor:secondary": "enum_recolor_tool_sampling_mode_secondary_color",
};
for (const cap of ["flat", "round", "arrow", "filled"])
    for (const end of ["start", "end"])
        optionFiles[`opt-cap:${cap}:${end}`] = `enum_line_curve_cap_${{ round: "rounded", filled: "arrow_filled" }[cap] || cap}_${end}`;
for (const n of [3, 5, 11, 31, 51])
    optionFiles[`opt-sample:${n}`] = `enum_pixel_sample_mode_average${n}x${n}`;
for (const [k, v] of Object.entries(optionFiles))
    files[k] = v;

// --- Colores ------------------------------------------------------------------------------

let primary = null, secondary = null;

export function setActiveColors(p, s) {
    primary = p;
    secondary = s;
    refreshIcons();
}

function cssVar(name) {
    return getComputedStyle(document.documentElement).getPropertyValue(name).trim() || "#000";
}
const fg = () => cssVar("--text");
const accent = () => cssVar("--accent");

const rgb = (r, g, b, a = 1) => `rgba(${r},${g},${b},${a})`;
const css = (c) => rgb(c.r, c.g, c.b);
const mix = (a, b, t) => ({ r: a.r + (b.r - a.r) * t, g: a.g + (b.g - a.g) * t, b: a.b + (b.b - a.b) * t });
const W = { r: 255, g: 255, b: 255 }, K = { r: 0, g: 0, b: 0 };
const tint = (active, fallback) => (active ? { r: active.r, g: active.g, b: active.b } : fallback);
const lightness = (c) => (Math.max(c.r, c.g, c.b) + Math.min(c.r, c.g, c.b)) / 510;
const outlineFor = (c) => css(lightness(c) < 0.25 ? mix(c, W, 0.45) : mix(c, K, 0.55));

function linear(ctx, x0, y0, x1, y1, stops) {
    const g = ctx.createLinearGradient(x0, y0, x1, y1);
    for (const [t, c] of stops) g.addColorStop(t, c);
    return g;
}

function poly(ctx, pts, close = true) {
    ctx.beginPath();
    pts.forEach(([x, y], i) => (i ? ctx.lineTo(x, y) : ctx.moveTo(x, y)));
    if (close) ctx.closePath();
}

function stroke(ctx, color, width, cap = "butt", join = "miter") {
    ctx.strokeStyle = color;
    ctx.lineWidth = width;
    ctx.lineCap = cap;
    ctx.lineJoin = join;
    ctx.stroke();
}

function roundRect(ctx, x, y, w, h, r) {
    ctx.beginPath();
    ctx.roundRect(x, y, w, h, r);
}

// --- Herramientas con los colores activos y la mano (rejilla de 20 px) ------------------

function drawBrush(ctx) {
    const paint = tint(primary, { r: 46, g: 110, b: 210 });
    ctx.save();
    ctx.translate(2, 18);
    ctx.rotate(-Math.PI / 4);
    ctx.beginPath();
    ctx.moveTo(0, 0.9);
    ctx.bezierCurveTo(1.4, -1.6, 4.8, -2.9, 8.2, -2.5);
    ctx.lineTo(8.2, 2.5);
    ctx.bezierCurveTo(5, 2.9, 2, 2.4, 0, 0.9);
    ctx.fillStyle = linear(ctx, 0, -2.6, 0, 2.6, [[0, css(mix(paint, W, 0.35))], [1, css(paint)]]);
    ctx.fill();
    stroke(ctx, outlineFor(paint), 0.8);
    ctx.fillStyle = linear(ctx, 0, -2.6, 0, 2.6, [[0, rgb(236, 240, 245)], [1, rgb(140, 150, 162)]]);
    ctx.fillRect(8.2, -2.6, 3.2, 5.2);
    ctx.strokeStyle = rgb(80, 88, 98);
    ctx.lineWidth = 0.8;
    ctx.strokeRect(8.2, -2.6, 3.2, 5.2);
    ctx.beginPath();
    ctx.moveTo(11.4, -2);
    ctx.lineTo(20.6, -1.2);
    ctx.quadraticCurveTo(22.2, 0, 20.6, 1.2);
    ctx.lineTo(11.4, 2);
    ctx.closePath();
    ctx.fillStyle = linear(ctx, 0, -2, 0, 2, [[0, rgb(112, 118, 128)], [1, rgb(52, 56, 64)]]);
    ctx.fill();
    stroke(ctx, rgb(30, 32, 38), 0.8);
    ctx.restore();
}

function drawFill(ctx) {
    const color = tint(primary, { r: 40, g: 110, b: 215 });
    ctx.beginPath();
    ctx.moveTo(7.6, 8.4);
    ctx.bezierCurveTo(3, 8, 0.8, 11, 1.2, 15);
    ctx.bezierCurveTo(1.4, 17.4, 2.6, 18.6, 4, 18.6);
    ctx.bezierCurveTo(4.6, 16, 3.6, 13.4, 5.4, 12);
    ctx.bezierCurveTo(6.4, 11.2, 7.6, 11.2, 8.6, 11.4);
    ctx.closePath();
    ctx.fillStyle = linear(ctx, 0, 8, 0, 19, [[0, css(mix(color, W, 0.3))], [1, css(color)]]);
    ctx.fill();
    stroke(ctx, outlineFor(color), 0.8);
    ctx.beginPath();
    ctx.moveTo(8.2, 9.8);
    ctx.bezierCurveTo(6.6, 4.4, 12.2, 1.4, 15.8, 8.6);
    stroke(ctx, rgb(60, 64, 72), 1.1, "round");
    poly(ctx, [[12.6, 5.4], [18.6, 11.4], [12.6, 17.4], [6.6, 11.4]]);
    ctx.fillStyle = linear(ctx, 7, 6, 18, 17, [[0, rgb(222, 226, 232)], [1, rgb(120, 128, 140)]]);
    ctx.fill();
    stroke(ctx, rgb(64, 70, 80), 0.9, "round", "round");
    poly(ctx, [[12.6, 5.4], [15, 7.8], [9, 13.8], [6.6, 11.4]]);
    ctx.fillStyle = rgb(84, 90, 100);
    ctx.fill();
    stroke(ctx, rgb(64, 70, 80), 0.9, "round", "round");
    poly(ctx, [[11.4, 7], [13, 8.6], [8.6, 13], [7, 11.4]]);
    ctx.fillStyle = css(color);
    ctx.fill();
}

function drawRecolor(ctx) {
    const p = tint(primary, { r: 50, g: 120, b: 220 }), s = tint(secondary, { r: 225, g: 80, b: 50 });
    const disc = (x, y, c) => {
        ctx.beginPath();
        ctx.arc(x, y, 4.4, 0, Math.PI * 2);
        ctx.fillStyle = css(c);
        ctx.fill();
        stroke(ctx, outlineFor(c), 0.9);
    };
    disc(14, 6, s);
    disc(6, 14, p);
    ctx.beginPath();
    ctx.moveTo(13.6, 6.4);
    ctx.lineTo(8.6, 11.4);
    stroke(ctx, rgb(40, 110, 92), 4.4);
    ctx.stroke();
    stroke(ctx, rgb(236, 248, 244), 2.6);
    poly(ctx, [[6, 14], [6.4, 8.6], [11.4, 13.6]]);
    ctx.fillStyle = rgb(236, 248, 244);
    ctx.fill();
    stroke(ctx, rgb(40, 110, 92), 0.9, "round", "round");
}

function drawGradientTool(ctx) {
    ctx.fillStyle = rgb(232, 235, 239);
    ctx.fillRect(2.4, 2.4, 15.2, 15.2);
    ctx.strokeStyle = rgb(96, 102, 112);
    ctx.lineWidth = 0.8;
    ctx.strokeRect(2.4, 2.4, 15.2, 15.2);
    ctx.fillStyle = linear(ctx, 4.5, 4.5, 15.5, 15.5, [[0, css(tint(primary, { r: 56, g: 120, b: 230 }))],
                                                      [1, css(tint(secondary, { r: 160, g: 72, b: 205 }))]]);
    ctx.fillRect(4.4, 4.4, 11.2, 11.2);
}

const handOutline = rgb(110, 66, 28);
const skin = (ctx, y0, y1) => linear(ctx, 0, y0, 0, y1, [[0, rgb(246, 206, 148)], [1, rgb(222, 160, 88)]]);

function drawPan(ctx) {
    // Mano abierta: cuatro dedos rectos y el pulgar en diagonal a la izquierda.
    ctx.beginPath();
    ctx.roundRect(5.5, 4.5, 3, 9, 1.5);
    ctx.roundRect(8.5, 2.5, 3, 11, 1.5);
    ctx.roundRect(11.5, 3.5, 3, 10, 1.5);
    ctx.roundRect(14.5, 5.5, 3, 8, 1.5);
    ctx.roundRect(5.5, 9.5, 12, 8.5, 3);
    ctx.save();
    ctx.translate(6.4, 14.2);
    ctx.rotate((50 * Math.PI) / 180);
    ctx.roundRect(-6, -1.6, 7.5, 3.2, 1.6);
    ctx.restore();
    // El contorno de la unión: trazo grueso por debajo y relleno encima.
    ctx.lineJoin = "round";
    ctx.strokeStyle = handOutline;
    ctx.lineWidth = 2;
    ctx.stroke();
    ctx.fillStyle = skin(ctx, 2, 18);
    ctx.fill();
    ctx.beginPath();
    for (const [x, y0] of [[8.5, 6], [11.5, 5], [14.5, 7]]) {
        ctx.moveTo(x, y0);
        ctx.lineTo(x, 11);
    }
    stroke(ctx, handOutline, 1);
}

function drawPanGrab(ctx) {
    // La misma mano agarrando, vista por el dorso: los dedos se doblan hacia dentro y el pulgar
    // queda recogido detrás, asomando por la izquierda.
    ctx.save();
    ctx.translate(6.5, 14.5);
    ctx.rotate((-60 * Math.PI) / 180);
    roundRect(ctx, -3.5, -1.6, 6.5, 3.2, 1.6);
    ctx.fillStyle = rgb(226, 168, 98);
    ctx.fill();
    stroke(ctx, handOutline, 1, "round", "round");
    ctx.restore();
    ctx.beginPath();
    ctx.roundRect(5.5, 7, 3, 5, 1.5);
    ctx.roundRect(8.5, 6, 3, 6, 1.5);
    ctx.roundRect(11.5, 6, 3, 6, 1.5);
    ctx.roundRect(14.5, 7, 3, 5, 1.5);
    ctx.roundRect(5.5, 8.5, 12, 9.5, 3);
    ctx.lineJoin = "round";
    ctx.strokeStyle = handOutline;
    ctx.lineWidth = 2;
    ctx.stroke();
    ctx.fillStyle = skin(ctx, 5, 18);
    ctx.fill();
    ctx.beginPath();
    for (const [x, y0] of [[8.5, 8.5], [11.5, 7.5], [14.5, 8.5]]) {
        ctx.moveTo(x, y0);
        ctx.lineTo(x, 10.5);
    }
    stroke(ctx, handOutline, 1);
}

// --- Barra principal (rejilla de 16 px) -----------------------------------------------------

// De Cortar a Anular la selección, como los de Paint.NET 4 (los menús llevan los PNG): la tijera
// con los mangos azules, las dos hojas, el portapapeles, recortar con la foto y la X roja sobre
// la selección (los mismos dibujos que en PdnIcons.cpp).

// Hoja blanca con la esquina de arriba a la derecha doblada.
function drawSheet(ctx, x, y, w, h, fold) {
    const line = rgb(112, 116, 124);
    poly(ctx, [[x, y], [x + w - fold, y], [x + w, y + fold], [x + w, y + h], [x, y + h]]);
    ctx.fillStyle = "#fff";
    ctx.fill();
    stroke(ctx, line, 1, "square");
    poly(ctx, [[x + w - fold, y], [x + w - fold, y + fold], [x + w, y + fold]]);
    ctx.fillStyle = rgb(218, 222, 228);
    ctx.fill();
    stroke(ctx, line, 1, "square");
}

function drawCut(ctx) {
    // Hojas grises en V que se cruzan en el eje y mangos azules en anilla.
    ctx.fillStyle = rgb(86, 92, 102);
    poly(ctx, [[2.6, 0.4], [4.4, 0.4], [10, 10.2], [8.6, 11]]);
    ctx.fill();
    poly(ctx, [[13.4, 0.4], [11.6, 0.4], [6, 10.2], [7.4, 11]]);
    ctx.fill();
    for (const cx of [4.4, 11.6]) {
        ellipseAt(ctx, cx - 2.5, 12.9 - 2.2, 5, 4.4);
        stroke(ctx, rgb(40, 84, 180), 1.7);
    }
    ellipseAt(ctx, 8 - 0.75, 8.2 - 0.75, 1.5, 1.5);
    ctx.fillStyle = rgb(200, 206, 214);
    ctx.fill();
}

function drawCopy(ctx) {
    drawSheet(ctx, 1.5, 0.5, 8, 10, 3);
    drawSheet(ctx, 5.5, 4.5, 9, 11, 3);
}

function drawPaste(ctx) {
    // Portapapeles de cartón con la pinza oscura y una hoja delante.
    roundRect(ctx, 1.5, 1.5, 10, 13, 1);
    ctx.fillStyle = rgb(234, 174, 84);
    ctx.fill();
    stroke(ctx, rgb(178, 120, 42), 1);
    roundRect(ctx, 4, 0.3, 5, 3, 1.2);
    ctx.fillStyle = rgb(72, 80, 76);
    ctx.fill();
    drawSheet(ctx, 7.5, 6.5, 7, 9, 2.5);
}

function drawCrop(ctx) {
    // La foto (cielo y montañas) dentro de la selección punteada y las marcas de recorte, que
    // sobresalen por arriba a la izquierda y por abajo a la derecha.
    const navy = rgb(36, 52, 134);
    ctx.fillStyle = rgb(196, 216, 246);
    ctx.fillRect(5, 5, 6, 6);
    ctx.fillStyle = navy;
    poly(ctx, [[5, 11], [7.1, 7.4], [8.6, 9.4], [9.6, 8.1], [11, 11]]);
    ctx.fill();
    ctx.setLineDash([1, 1]);
    ctx.beginPath();
    ctx.rect(3.5, 3.5, 9, 9);
    stroke(ctx, navy, 1);
    ctx.setLineDash([]);
    ctx.beginPath();
    ctx.moveTo(3.5, 0); ctx.lineTo(3.5, 6);
    ctx.moveTo(0, 3.5); ctx.lineTo(6, 3.5);
    ctx.moveTo(12.5, 10); ctx.lineTo(12.5, 16);
    ctx.moveTo(10, 12.5); ctx.lineTo(16, 12.5);
    stroke(ctx, navy, 1);
}

function drawDeselect(ctx) {
    // Selección punteada con el interior azul y, encima, la X roja con borde blanco.
    ctx.fillStyle = rgb(204, 226, 250);
    ctx.fillRect(5, 5, 10, 10);
    ctx.setLineDash([2, 1]);
    ctx.beginPath();
    ctx.rect(5.5, 5.5, 9, 9);
    stroke(ctx, rgb(62, 70, 86), 1);
    ctx.setLineDash([]);
    ctx.beginPath();
    ctx.moveTo(2, 2); ctx.lineTo(7.5, 7.5);
    ctx.moveTo(7.5, 2); ctx.lineTo(2, 7.5);
    stroke(ctx, "#fff", 4.2, "round");
    stroke(ctx, rgb(224, 38, 50), 2.2, "round");
}

// --- Herramientas con sus dibujos de siempre (PdnIcons.cpp, rejilla de 20 px) -------------

function ants(ctx) {
    ctx.strokeStyle = rgb(65, 75, 88);
    ctx.lineWidth = 1.2;
    ctx.setLineDash([2.5 * 1.2, 1.8 * 1.2]);
}

function ellipseAt(ctx, x, y, w, h) {
    ctx.beginPath();
    ctx.ellipse(x + w / 2, y + h / 2, w / 2, h / 2, 0, 0, Math.PI * 2);
}

function fillStroke(ctx, fill, line, width) {
    if (fill) {
        ctx.fillStyle = fill;
        ctx.fill();
    }
    if (line) {
        ctx.strokeStyle = line;
        ctx.lineWidth = width;
        ctx.stroke();
    }
}

function drawRectSelect(ctx) {
    ctx.fillStyle = rgb(178, 215, 245);
    ctx.fillRect(3, 3, 14, 14);
    ants(ctx);
    ctx.strokeRect(3, 3, 14, 14);
    ctx.setLineDash([]);
}

function drawEllipseSelect(ctx) {
    ellipseAt(ctx, 3, 3, 14, 14);
    ctx.fillStyle = rgb(137, 190, 233);
    ctx.fill();
    ants(ctx);
    ctx.stroke();
    ctx.setLineDash([]);
}

function drawLasso(ctx) {
    ellipseAt(ctx, 3.2, 2, 12.4, 9.8);
    ctx.fillStyle = rgb(178, 215, 245);
    ctx.fill();
    stroke(ctx, rgb(50, 106, 176), 1.7, "round");
    ctx.beginPath();
    ctx.moveTo(9, 11.8);
    ctx.bezierCurveTo(9.4, 15, 13.8, 15.4, 12.2, 18.6);
    stroke(ctx, rgb(50, 106, 176), 1.7, "round");
}

function drawMagicWand(ctx) {
    const line = (x0, y0, x1, y1, color, width) => {
        ctx.beginPath();
        ctx.moveTo(x0, y0);
        ctx.lineTo(x1, y1);
        stroke(ctx, color, width, "round");
    };
    line(3, 17, 11, 9, rgb(74, 85, 101), 3);
    line(11, 9, 13, 7, rgb(196, 208, 222), 3);
    const sparkle = (cx, cy, r, color, w) => {
        line(cx, cy - r, cx, cy + r, color, w);
        line(cx - r, cy, cx + r, cy, color, w);
    };
    sparkle(15.5, 4, 3.2, rgb(255, 196, 36), 1.6);
    sparkle(9.5, 3, 1.9, rgb(255, 226, 120), 1.2);
    sparkle(18, 9.5, 1.7, rgb(255, 226, 120), 1.2);
}

const moveArrow = [[2, 1], [2, 12.5], [5, 9.8], [7, 14.2], [8.9, 13.3], [7, 9.2], [11, 8.8]];

// La cruz con cuatro puntas de las dos herramientas Mover.
function moveCross(ctx) {
    const cx = 14.5, cy = 14.5, r = 5, h = 2, c = rgb(64, 84, 110);
    ctx.beginPath();
    ctx.moveTo(cx, cy - r); ctx.lineTo(cx, cy + r);
    ctx.moveTo(cx - r, cy); ctx.lineTo(cx + r, cy);
    stroke(ctx, c, 1.3, "round");
    ctx.fillStyle = c;
    for (const tri of [[[cx, cy - r - 0.8], [cx - h, cy - r + 1.6], [cx + h, cy - r + 1.6]],
                       [[cx, cy + r + 0.8], [cx - h, cy + r - 1.6], [cx + h, cy + r - 1.6]],
                       [[cx - r - 0.8, cy], [cx - r + 1.6, cy - h], [cx - r + 1.6, cy + h]],
                       [[cx + r + 0.8, cy], [cx + r - 1.6, cy - h], [cx + r - 1.6, cy + h]]]) {
        poly(ctx, tri);
        ctx.fill();
    }
}

function drawMove(ctx) {
    poly(ctx, moveArrow);
    fillStroke(ctx, rgb(96, 146, 205), rgb(32, 56, 92), 1);
    moveCross(ctx);
}

function drawMoveSelection(ctx) {
    poly(ctx, moveArrow);
    stroke(ctx, rgb(104, 154, 212), 1.3, "butt", "round");
    moveCross(ctx);
}

function drawZoom(ctx) {
    ctx.beginPath();
    ctx.moveTo(12.6, 12.6);
    ctx.lineTo(17.6, 17.6);
    stroke(ctx, rgb(40, 80, 140), 3, "round");
    ellipseAt(ctx, 2.2, 2.2, 11.6, 11.6);
    stroke(ctx, rgb(40, 80, 140), 1.8);
    ctx.fillStyle = rgb(50, 60, 76);
    for (let i = 0; i < 4; ++i)
        ctx.fillRect(5 + (i % 2) * 3.3, 5 + Math.floor(i / 2) * 3.3, 2.7, 2.7);
}

function drawEraser(ctx) {
    ctx.save();
    ctx.translate(10, 10);
    ctx.rotate((-35 * Math.PI) / 180);
    roundRect(ctx, -8.4, -3.6, 16.8, 7.2, 1.4);
    ctx.fillStyle = rgb(176, 80, 196);
    ctx.fill();
    roundRect(ctx, -1.2, -3.6, 9.6, 7.2, 1.4);
    ctx.fillStyle = rgb(246, 236, 248);
    ctx.fill();
    roundRect(ctx, -8.4, -3.6, 16.8, 7.2, 1.4);
    stroke(ctx, rgb(90, 40, 104), 0.9);
    ctx.beginPath();
    ctx.moveTo(-1.2, -3.6);
    ctx.lineTo(-1.2, 3.6);
    stroke(ctx, rgb(90, 40, 104), 0.9);
    ctx.restore();
}

function drawPencil(ctx) {
    ctx.save();
    ctx.translate(2, 18);
    ctx.rotate(-Math.PI / 4);
    poly(ctx, [[0, 0], [4.6, -1.8], [4.6, 1.8]]);
    fillStroke(ctx, rgb(236, 210, 160), rgb(90, 70, 40), 0.7);
    poly(ctx, [[0, 0], [1.8, -0.7], [1.8, 0.7]]);
    ctx.fillStyle = rgb(50, 50, 56);
    ctx.fill();
    const edge = rgb(120, 84, 40);
    ctx.beginPath();
    ctx.rect(4.6, -1.8, 13.4, 3.6);
    fillStroke(ctx, linear(ctx, 0, -1.8, 0, 1.8, [[0, rgb(240, 206, 140)], [1, rgb(200, 150, 80)]]), edge, 0.7);
    ctx.beginPath();
    ctx.rect(18, -1.8, 1.6, 3.6);
    fillStroke(ctx, rgb(170, 176, 186), edge, 0.7);
    roundRect(ctx, 19.6, -1.8, 2.6, 3.6, 1.2);
    fillStroke(ctx, rgb(236, 120, 130), edge, 0.7);
    ctx.restore();
}

function drawColorPicker(ctx) {
    ctx.save();
    ctx.translate(2.2, 17.8);
    ctx.rotate(-Math.PI / 4);
    poly(ctx, [[0, 0], [4.4, -1.1], [4.4, 1.1]]);
    fillStroke(ctx, rgb(70, 140, 230), rgb(40, 70, 120), 0.7);
    ctx.beginPath();
    ctx.rect(4.4, -1.6, 7.4, 3.2);
    fillStroke(ctx, rgb(236, 243, 251), rgb(80, 96, 118), 0.8);
    ctx.fillStyle = rgb(70, 140, 230);
    ctx.fillRect(4.8, -1.2, 3, 2.4);
    ctx.beginPath();
    ctx.rect(11.8, -2.4, 2.2, 4.8);
    fillStroke(ctx, rgb(150, 160, 172), rgb(60, 68, 80), 0.8);
    roundRect(ctx, 14, -3.2, 7.6, 6.4, 3.2);
    fillStroke(ctx, linear(ctx, 0, -3.2, 0, 3.2, [[0, rgb(96, 150, 225)], [1, rgb(24, 64, 140)]]), rgb(18, 44, 96), 0.8);
    ctx.restore();
}

function drawCloneStamp(ctx) {
    ellipseAt(ctx, 7, 1, 6, 5.2);
    fillStroke(ctx, rgb(82, 90, 104), rgb(38, 42, 50), 0.9);
    ctx.beginPath();
    ctx.rect(8.6, 4.8, 2.8, 5.4);
    fillStroke(ctx, rgb(112, 120, 134), rgb(38, 42, 50), 0.9);
    poly(ctx, [[5, 10.2], [15, 10.2], [16.6, 14.2], [3.4, 14.2]]);
    fillStroke(ctx, linear(ctx, 4, 10, 16, 15, [[0, rgb(248, 182, 88)], [1, rgb(210, 130, 36)]]), rgb(140, 84, 20), 0.9);
    ctx.beginPath();
    ctx.rect(3.2, 14.6, 13.6, 2.6);
    fillStroke(ctx, rgb(184, 110, 28), rgb(140, 84, 20), 0.9);
}

function drawTextTool(ctx) {
    // "T" con remates, gris, como en Paint.NET.
    ctx.beginPath();
    ctx.moveTo(2.5, 2); ctx.lineTo(17.5, 2); ctx.lineTo(17.5, 6.2); ctx.lineTo(16.2, 6.2);
    ctx.quadraticCurveTo(15.8, 3.8, 13.2, 3.6); ctx.lineTo(11.4, 3.6); ctx.lineTo(11.4, 16.2);
    ctx.quadraticCurveTo(11.6, 17.2, 13.6, 17.2); ctx.lineTo(13.6, 18.2); ctx.lineTo(6.4, 18.2); ctx.lineTo(6.4, 17.2);
    ctx.quadraticCurveTo(8.4, 17.2, 8.6, 16.2); ctx.lineTo(8.6, 3.6); ctx.lineTo(6.8, 3.6);
    ctx.quadraticCurveTo(4.2, 3.8, 3.8, 6.2); ctx.lineTo(2.5, 6.2); ctx.closePath();
    fillStroke(ctx, rgb(128, 136, 150), rgb(70, 76, 86), 0.6);
}

function drawLineTool(ctx) {
    ctx.beginPath();
    ctx.moveTo(3.4, 16.4);
    ctx.bezierCurveTo(7, 6, 13, 18, 16.8, 4);
    stroke(ctx, rgb(158, 172, 192), 1.9, "round");
    for (const [x, y] of [[3.4, 16.4], [16.8, 4]]) {
        ctx.beginPath();
        ctx.arc(x, y, 2.3, 0, Math.PI * 2);
        fillStroke(ctx, rgb(100, 154, 216), rgb(28, 60, 100), 0.9);
    }
}

function drawShapesTool(ctx) {
    ctx.beginPath();
    ctx.rect(1.6, 2.8, 9.4, 9.4);
    fillStroke(ctx, rgb(80, 138, 210), rgb(28, 60, 104), 0.9);
    poly(ctx, [[14.6, 6.2], [19, 16.8], [10.2, 16.8]]);
    fillStroke(ctx, rgb(106, 184, 110), rgb(34, 92, 52), 0.9);
    ellipseAt(ctx, 5.8, 8.2, 8.8, 8.8);
    fillStroke(ctx, rgb(170, 98, 210), rgb(84, 40, 110), 0.9);
}

// --- Opciones de herramienta (Icons.cpp: rejilla de 32 px con un margen de 3) -------------

const options = {
    // Trama de relleno (Icons::fillPattern de Kaint): un píxel de la trama por píxel del icono de
    // 16, con el color del texto sobre el de fondo y un borde.
    fill(ctx, index) {
        ctx.fillStyle = cssVar("--base");
        ctx.fillRect(0, 0, 32, 32);
        ctx.fillStyle = fg();
        for (let y = 0; y < 16; ++y)
            for (let x = 0; x < 16; ++x)
                if (patternBit(Number(index), x, y))
                    ctx.fillRect(x * 2, y * 2, 2, 2);
        ctx.strokeStyle = fg();
        ctx.lineWidth = 2;
        ctx.strokeRect(1, 1, 30, 30);
    },
    // Como las figuras del menú de Paint.NET (Icons::shape de Kaint): rellenas de azul con el
    // contorno azul claro y los polígonos con su número de lados; las personalizadas, en línea.
    shape(ctx, ...type) {
        const id = type.join(":");
        ctx.beginPath();
        if (id.startsWith("custom:")) {
            shapePath(ctx, id, 4, 5, 24, 22, 4);
            stroke(ctx, fg(), 1.6);
            return;
        }
        shapePath(ctx, id, 2, 3, 28, 26, 5);
        ctx.fillStyle = "#4f86b8";
        ctx.fill();
        ctx.lineJoin = "round";
        stroke(ctx, "#b9dcff", 1.7);
        const sides = { pentagon: 5, hexagon: 6, heptagon: 7, octagon: 8 }[id];
        if (sides) {
            ctx.fillStyle = "#fff";
            ctx.font = "bold 11px sans-serif";
            ctx.textAlign = "center";
            ctx.textBaseline = "middle";
            ctx.fillText(String(sides), 16, 17);
        }
    },
    sample(ctx, n) {
        ctx.strokeStyle = fg(); ctx.lineWidth = 1; ctx.strokeRect(4.5, 4.5, 23, 23);
        const side = Math.min(19, 2.5 + Math.log2(Math.max(1, Number(n))) * 1.6);
        ctx.fillStyle = accent();
        ctx.fillRect(16 - side / 2, 16 - side / 2, side, side);
    },
};

// Estilo de guion (Icons::dash de Kaint): una raya de 2 px a lo ancho de un icono de 28 × 16, así
// se distingue el dibujo, del color del texto.
export function dashIcon(style) {
    const patterns = { solid: [], dash: [6, 3], dot: [2, 2], dashdot: [6, 2, 2, 2], dashdotdot: [6, 2, 2, 2, 2, 2] };
    const dpr = window.devicePixelRatio || 1, canvas = document.createElement("canvas");
    canvas.className = "kicon dash-icon";
    canvas.width = Math.round(28 * dpr);
    canvas.height = Math.round(16 * dpr);
    canvas.style.width = "28px";
    canvas.style.height = "16px";
    const ctx = canvas.getContext("2d");
    ctx.scale(dpr, dpr);
    ctx.fillStyle = fg();
    const pattern = patterns[style] || [];
    if (!pattern.length) {
        ctx.fillRect(1, 7, 26, 2);
    } else {
        for (let x = 1, i = 0; x <= 26; x += pattern[i], i = (i + 1) % pattern.length)
            if (i % 2 === 0)
                ctx.fillRect(x, 7, Math.min(pattern[i], 27 - x), 2);
    }
    return canvas;
}

// Formas de la herramienta Formas (AppState.cpp de Kaint), en el rectángulo x, y, w, h.
export const ShapeTypes = [
    ["rectangle", "Rectángulo"], ["roundedrect", "Rectángulo redondeado"], ["ellipse", "Elipse"], ["diamond", "Rombo"],
    ["trapezoid", "Trapecio"], ["parallelogram", "Paralelogramo"], ["triangle", "Triángulo"],
    ["righttriangle", "Triángulo rectángulo"], ["pentagon", "Pentágono"], ["hexagon", "Hexágono"],
    ["heptagon", "Heptágono"], ["octagon", "Octógono"], ["star3", "Estrella de 3 puntas"], ["star4", "Estrella de 4 puntas"],
    ["star5", "Estrella de 5 puntas"], ["star6", "Estrella de 6 puntas"], ["arrow", "Flecha"],
    ["notchedarrow", "Flecha con muesca"], ["pentagonarrow", "Flecha pentagonal"], ["chevronarrow", "Galón"],
    ["rectcallout", "Bocadillo rectangular"], ["roundedrectcallout", "Bocadillo redondeado"],
    ["ellipsecallout", "Bocadillo elíptico"], ["cloudcallout", "Bocadillo de nube"], ["lightningbolt", "Rayo"],
    ["checkmark", "Marca de verificación"], ["multiply", "Multiplicar"], ["gear", "Engranaje"], ["heart", "Corazón"],
];

// Contorno de la nube del bocadillo de nube (el mismo en Kaint, AppState.cpp): desde CloudStart,
// cada bulto es una curva [control x, control y, hasta x, hasta y], en fracciones del rectángulo.
const CloudStart = [0.13, 0.269];
const CloudPuffs = [
    [0.093, 0.149, 0.244, 0.131], [0.294, -0.02, 0.47, 0.047], [0.616, -0.06, 0.715, 0.078], [0.907, 0.058, 0.897, 0.214],
    [1.072, 0.3, 0.949, 0.433], [1.04, 0.605, 0.813, 0.64], [0.734, 0.817, 0.529, 0.728], [0.333, 0.82, 0.256, 0.648],
    [0.062, 0.625, 0.118, 0.474], [-0.004, 0.367, 0.13, 0.269],
];

export function shapePath(ctx, type, x, y, w, h, cornerRadius = 20) {
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    // Formas personalizadas (.xaml), estiradas hasta llenar el rectángulo.
    if (type.startsWith("custom:")) {
        const custom = CustomShapes.find(type.slice(7));
        if (custom) {
            tracePath(ctx, fittedPath(custom.path, x, y, w, h));
            return;
        }
        type = "rectangle";
    }
    const at = (fx, fy) => [x + fx * w, y + fy * h];
    const polygon = (pts) => {
        pts.forEach(([fx, fy], i) => (i ? ctx.lineTo(...at(fx, fy)) : ctx.moveTo(...at(fx, fy))));
        ctx.closePath();
    };
    const regular = (n, startDeg, inner) => {
        const count = inner > 0 ? n * 2 : n, pts = [];
        for (let i = 0; i < count; ++i) {
            const a = ((startDeg + (i * 360) / count) * Math.PI) / 180, k = inner > 0 && i % 2 ? inner : 1;
            pts.push([0.5 + 0.5 * k * Math.cos(a), 0.5 + 0.5 * k * Math.sin(a)]);
        }
        polygon(pts);
    };
    const ellipse = (fx0, fy0, fx1, fy1) => {
        const [ax, ay] = at(fx0, fy0), [bx, by] = at(fx1, fy1);
        ctx.moveTo(bx, (ay + by) / 2);
        ctx.ellipse((ax + bx) / 2, (ay + by) / 2, Math.abs(bx - ax) / 2, Math.abs(by - ay) / 2, 0, 0, Math.PI * 2);
    };
    switch (type) {
    case "rectangle": ctx.rect(x, y, w, h); break;
    case "roundedrect": ctx.roundRect(x, y, w, h, Math.min(cornerRadius, Math.min(w, h) / 2)); break;
    case "ellipse": ellipse(0, 0, 1, 1); break;
    case "diamond": polygon([[0.5, 0], [1, 0.5], [0.5, 1], [0, 0.5]]); break;
    case "trapezoid": polygon([[0.2, 0], [0.8, 0], [1, 1], [0, 1]]); break;
    case "parallelogram": polygon([[0.25, 0], [1, 0], [0.75, 1], [0, 1]]); break;
    case "triangle": polygon([[0.5, 0], [1, 1], [0, 1]]); break;
    case "righttriangle": polygon([[0, 0], [1, 1], [0, 1]]); break;
    case "pentagon": regular(5, -90, 0); break;
    case "hexagon": regular(6, 0, 0); break;
    case "heptagon": regular(7, -90, 0); break;
    case "octagon": regular(8, 22.5, 0); break;
    case "star3": regular(3, -90, 0.3); break;
    case "star4": regular(4, -90, 0.4); break;
    case "star5": regular(5, -90, 0.382); break;
    case "star6": regular(6, -90, 0.55); break;
    case "arrow": polygon([[0, 0.3], [0.6, 0.3], [0.6, 0], [1, 0.5], [0.6, 1], [0.6, 0.7], [0, 0.7]]); break;
    case "notchedarrow": polygon([[0, 0.3], [0.6, 0.3], [0.6, 0], [1, 0.5], [0.6, 1], [0.6, 0.7], [0, 0.7], [0.15, 0.5]]); break;
    case "pentagonarrow": polygon([[0, 0], [0.75, 0], [1, 0.5], [0.75, 1], [0, 1]]); break;
    case "chevronarrow": polygon([[0, 0], [0.75, 0], [1, 0.5], [0.75, 1], [0, 1], [0.25, 0.5]]); break;
    case "rectcallout": polygon([[0, 0], [1, 0], [1, 0.75], [0.45, 0.75], [0.2, 1], [0.25, 0.75], [0, 0.75]]); break;
    // Los bocadillos, cada uno con un solo contorno (como en Kaint, AppState.cpp shapePath): la cola
    // sale del borde de abajo, entre 0,25 y 0,45 del ancho, hasta la punta (0,2; 1). Antes eran
    // varias figuras encima (la cola sobre el cuerpo y la nube con sus círculos), y al trazarlas se
    // veían todas las líneas.
    case "roundedrectcallout": {
        const r = Math.min(w, 0.75 * h) * 0.2, b = y + 0.75 * h;
        ctx.moveTo(x + r, y);
        ctx.arcTo(x + w, y, x + w, b, r);
        ctx.arcTo(x + w, b, x, b, r);
        ctx.lineTo(...at(0.45, 0.75));
        ctx.lineTo(...at(0.2, 1));
        ctx.lineTo(...at(0.25, 0.75));
        ctx.arcTo(x, b, x, y, r);
        ctx.arcTo(x, y, x + w, y, r);
        ctx.closePath();
        break;
    }
    case "ellipsecallout": {
        // La elipse (arriba, 0,8 del alto) abierta donde sale la cola.
        const cx = x + w / 2, cy = y + 0.4 * h, rx = w / 2, ry = 0.4 * h;
        const left = Math.acos(-0.5), right = Math.acos(-0.1);
        ctx.moveTo(cx + rx * Math.cos(left), cy + ry * Math.sin(left));
        ctx.ellipse(cx, cy, rx, ry, 0, left, right + 2 * Math.PI);
        ctx.lineTo(...at(0.2, 1));
        ctx.closePath();
        break;
    }
    case "cloudcallout": {
        // La nube: bultos (curvas) de un punto al siguiente alrededor, sin nada dentro; debajo, a la
        // izquierda, las dos burbujas del pensamiento.
        ctx.moveTo(...at(...CloudStart));
        for (const [qx, qy, px, py] of CloudPuffs)
            ctx.quadraticCurveTo(...at(qx, qy), ...at(px, py));
        ctx.closePath();
        ellipse(0.12, 0.8, 0.2, 0.88);
        ellipse(0.02, 0.92, 0.07, 0.98);
        break;
    }
    case "lightningbolt": polygon([[0.55, 0], [0.12, 0.56], [0.42, 0.56], [0.28, 1], [0.88, 0.38], [0.56, 0.38], [0.76, 0]]); break;
    case "checkmark": polygon([[0, 0.55], [0.15, 0.4], [0.38, 0.62], [0.85, 0.1], [1, 0.25], [0.38, 0.92]]); break;
    case "multiply":
        polygon([[0.15, 0], [0.5, 0.35], [0.85, 0], [1, 0.15], [0.65, 0.5], [1, 0.85], [0.85, 1], [0.5, 0.65], [0.15, 1],
                 [0, 0.85], [0.35, 0.5], [0, 0.15]]);
        break;
    case "gear": {
        const pts = [];
        for (let i = 0; i < 32; ++i) {
            const a = ((i * 360) / 32 - 90) * Math.PI / 180, k = i % 4 < 2 ? 0.5 : 0.38;
            pts.push([0.5 + k * Math.cos(a), 0.5 + k * Math.sin(a)]);
        }
        polygon(pts);
        ellipse(0.35, 0.35, 0.65, 0.65);
        break;
    }
    case "heart":
        ctx.moveTo(...at(0.5, 0.25));
        ctx.bezierCurveTo(...at(0.5, 0), ...at(0, 0), ...at(0, 0.3));
        ctx.bezierCurveTo(...at(0, 0.6), ...at(0.35, 0.75), ...at(0.5, 1));
        ctx.bezierCurveTo(...at(0.65, 0.75), ...at(1, 0.6), ...at(1, 0.3));
        ctx.bezierCurveTo(...at(1, 0), ...at(0.5, 0), ...at(0.5, 0.25));
        ctx.closePath();
        break;
    default: ctx.rect(x, y, w, h);
    }
}

export const shapeFillRule = (type) => (type.startsWith("custom:") ? CustomShapes.find(type.slice(7))?.path.rule || "nonzero"
    : type === "gear" ? "evenodd" : "nonzero");

// Las secciones del desplegable de formas (shapeGroups de Kaint): [nombre, [id...]].
export const ShapeGroups = [
    ["Formas básicas", ["rectangle", "roundedrect", "ellipse", "diamond", "trapezoid", "parallelogram", "triangle", "righttriangle"]],
    ["Polígonos y estrellas", ["pentagon", "hexagon", "heptagon", "octagon", "star3", "star4", "star5", "star6"]],
    ["Flechas", ["arrow", "notchedarrow", "pentagonarrow", "chevronarrow"]],
    ["Bocadillos", ["rectcallout", "roundedrectcallout", "ellipsecallout", "cloudcallout"]],
    ["Símbolos", ["lightningbolt", "checkmark", "multiply", "gear", "heart"]],
];

// Nombre de una forma (integrada o personalizada).
export function shapeName(type) {
    if (type.startsWith("custom:"))
        return CustomShapes.find(type.slice(7))?.name || "";
    const t = ShapeTypes.find(([id]) => id === type);
    return t ? t[1] : "";
}

// --- Creación ------------------------------------------------------------------------------

// Ojo de visibilidad (Icons::eye de Kaint): abierto con la pupila; cerrado, el párpado con
// pestañas. Y los botones de reproducir y pausa de las animaciones.
const foreground = () => getComputedStyle(document.documentElement).getPropertyValue("--text").trim() || "#000";
function drawEye(ctx, open) {
    const c = 8, w = 7, h = 16 * 0.32;
    ctx.strokeStyle = ctx.fillStyle = foreground();
    ctx.lineWidth = 1.6;
    ctx.lineCap = ctx.lineJoin = "round";
    ctx.beginPath();
    ctx.moveTo(c - w, c);
    ctx.quadraticCurveTo(c, c + 2 * h, c + w, c);
    if (open) {
        ctx.moveTo(c - w, c);
        ctx.quadraticCurveTo(c, c - 2 * h, c + w, c);
        ctx.stroke();
        ctx.beginPath();
        ctx.arc(c, c, h * 0.8, 0, Math.PI * 2);
        ctx.fill();
        return;
    }
    for (const t of [-0.6, 0, 0.6]) {
        const x = c + t * w, y = c + h * (1 - t * t) * 0.95;
        ctx.moveTo(x, y);
        ctx.lineTo(x + t * 2.5, y + 3.5);
    }
    ctx.stroke();
}

// Dos manchas translúcidas: con acumulación, donde se solapan el color se refuerza
// (Icons::fillAccumulate de Kaint).
function drawAccumulate(ctx, on) {
    const d = 16 * 0.62, a = [1, 1], b = [15 - d, 15 - d];
    ctx.save();
    ctx.globalAlpha = 150 / 255;
    ctx.fillStyle = accent();
    if (on) {
        for (const [x, y] of [a, b]) {
            ctx.beginPath();
            ctx.ellipse(x + d / 2, y + d / 2, d / 2, d / 2, 0, 0, Math.PI * 2);
            ctx.fill();
        }
    } else {
        ctx.beginPath();
        for (const [x, y] of [a, b]) {
            ctx.moveTo(x + d, y + d / 2);
            ctx.ellipse(x + d / 2, y + d / 2, d / 2, d / 2, 0, 0, Math.PI * 2);
        }
        ctx.fill("nonzero");
    }
    ctx.restore();
    ctx.strokeStyle = fg();
    ctx.lineWidth = 1;
    for (const [x, y] of [a, b]) {
        ctx.beginPath();
        ctx.ellipse(x + d / 2, y + d / 2, d / 2, d / 2, 0, 0, Math.PI * 2);
        ctx.stroke();
    }
}

function drawCollab(ctx) {
    // Dos personas, una detrás de otra: el modo colaborativo.
    const person = (hx, hy, r, x, y, w, h, fill, edge) => {
        ctx.fillStyle = fill;
        ctx.strokeStyle = edge;
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.moveTo(x, y + h);
        ctx.ellipse(x + w / 2, y + h, w / 2, h, 0, Math.PI, 0);
        ctx.closePath();
        ctx.fill();
        ctx.stroke();
        ctx.beginPath();
        ctx.arc(hx, hy, r, 0, Math.PI * 2);
        ctx.fill();
        ctx.stroke();
    };
    person(10.6, 4.6, 2.6, 6.6, 8.4, 8.4, 6.6, rgb(245, 152, 42), rgb(150, 88, 18));
    person(5.8, 6.2, 2.9, 0.8, 10.2, 10, 5.3, rgb(58, 132, 216), rgb(30, 76, 130));
}

// Candado (Alpha-Lock y otros bloqueos): el arco y el cuerpo, con el ojo de la cerradura.
function drawLock(ctx) {
    ctx.lineWidth = 1.6;
    ctx.strokeStyle = "#5a6470";
    ctx.beginPath();
    ctx.arc(8, 6.5, 3.2, Math.PI, 0);
    ctx.lineTo(11.2, 8);
    ctx.moveTo(4.8, 8);
    ctx.lineTo(4.8, 6.5);
    ctx.stroke();
    const g = ctx.createLinearGradient(0, 7.5, 0, 14.5);
    g.addColorStop(0, "#f7c94a");
    g.addColorStop(1, "#d79a12");
    ctx.fillStyle = g;
    ctx.strokeStyle = "#8a6208";
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.roundRect(3.5, 7.5, 9, 7, 1.5);
    ctx.fill();
    ctx.stroke();
    ctx.fillStyle = "#6b4a05";
    ctx.fillRect(7.4, 9.8, 1.2, 2.6);
}

// --- Los efectos nuevos de Paint.NET 5.2 (los de PdnIcons.cpp), en la rejilla de 16 px -------

// QColor::lighter / darker: el brillo por 'factor' (al pasarse del máximo, menos saturación).
function shadeHex(hex, factor) {
    let r = parseInt(hex.slice(1, 3), 16), g = parseInt(hex.slice(3, 5), 16), b = parseInt(hex.slice(5, 7), 16);
    const max = Math.max(r, g, b), min = Math.min(r, g, b);
    let v = max * factor, s = max ? ((max - min) / max) * 255 : 0;
    if (v > 255) {
        s = Math.max(0, s - (v - 255));
        v = 255;
    }
    if (max === min)
        return rgb(Math.round(v), Math.round(v), Math.round(v));
    const k = (c) => (c - min) / (max - min);
    const lo = v * (1 - s / 255);
    [r, g, b] = [r, g, b].map((c) => Math.round(lo + (v - lo) * k(c)));
    return rgb(r, g, b);
}

function drawSpherize(ctx) {
    // Una bola de cristal azul con su brillo y una rejilla curvada.
    const ball = ctx.createRadialGradient(6, 5.5, 0, 6, 5.5, 8.5);
    ball.addColorStop(0, "#d6ecff");
    ball.addColorStop(0.55, "#5d9ee0");
    ball.addColorStop(1, "#1c4f96");
    ellipseAt(ctx, 8 - 6.6, 8 - 6.6, 13.2, 13.2);
    fillStroke(ctx, ball, "#183c70", 1);
    ctx.strokeStyle = rgb(255, 255, 255, 120 / 255);
    ctx.lineWidth = 0.8;
    ellipseAt(ctx, 8 - 3.2, 8 - 6.4, 6.4, 12.8);
    ctx.stroke();
    ellipseAt(ctx, 8 - 6.4, 5, 12.8, 6);
    ctx.stroke();
}

function drawWaves(ctx) {
    // Dos ondas azules.
    for (let k = 0; k < 2; ++k) {
        const y = 5.5 + k * 5.5;
        ctx.beginPath();
        ctx.moveTo(1, y);
        ctx.bezierCurveTo(3.5, y - 4, 5.5, y - 4, 8, y);
        ctx.bezierCurveTo(10.5, y + 4, 12.5, y + 4, 15, y);
        stroke(ctx, rgb(255, 255, 255, 200 / 255), 3.4, "round");
        stroke(ctx, k ? "#1f6fc6" : "#3fa6e8", 1.8, "round");
    }
}

function drawOrderedDither(ctx) {
    // Un degradado de negro a blanco hecho con la trama de Bayer.
    const bayer = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]];
    ctx.fillStyle = "#fff";
    ctx.fillRect(1.5, 1.5, 13, 13);
    ctx.strokeStyle = "#505050";
    ctx.lineWidth = 1;
    ctx.strokeRect(1.5, 1.5, 13, 13);
    ctx.fillStyle = "#202020";
    for (let y = 0; y < 12; ++y)
        for (let x = 0; x < 12; ++x)
            if (bayer[y % 4][x % 4] < 16 - Math.floor((x * 16) / 12))
                ctx.fillRect(2 + x, 2 + y, 1, 1);
}

function drawHalftone(ctx) {
    // Tres puntos de tinta que se solapan: cian, magenta y amarillo.
    ctx.save();
    ctx.globalCompositeOperation = "multiply";
    for (const [x, y, c] of [[5.6, 6, "#00aeef"], [10.4, 6, "#ec008c"], [8, 10.4, "#fff200"]]) {
        ellipseAt(ctx, x - 4.4, y - 4.4, 8.8, 8.8);
        ctx.fillStyle = c;
        ctx.fill();
    }
    ctx.restore();
}

function drawLinocut(ctx) {
    // Papel con líneas de tinta en diagonal, más gruesas abajo.
    ctx.fillStyle = "#f5f2e9";
    ctx.fillRect(1.5, 1.5, 13, 13);
    ctx.strokeStyle = "#60584a";
    ctx.lineWidth = 1;
    ctx.strokeRect(1.5, 1.5, 13, 13);
    ctx.save();
    ctx.beginPath();
    ctx.rect(2, 2, 12, 12);
    ctx.clip();
    for (let k = -3; k < 7; ++k) {
        ctx.beginPath();
        ctx.moveTo(0, 4 + k * 3);
        ctx.lineTo(16, -12 + k * 3);
        stroke(ctx, "#1a1a1a", 0.6 + Math.max(0, k) * 0.3);
    }
    ctx.restore();
}

function drawMosaic(ctx) {
    // Teselas de colores en rejilla con la junta gris.
    const colors = ["#4f8fd8", "#e86a5a", "#f4c44c", "#6cc06a", "#f4c44c", "#4f8fd8", "#e86a5a", "#4f8fd8", "#6cc06a"];
    ctx.fillStyle = "#808080";
    ctx.fillRect(1, 1, 14, 14);
    colors.forEach((c, i) => {
        const x = 1.5 + (i % 3) * 4.5, y = 1.5 + Math.floor(i / 3) * 4.5;
        ctx.fillStyle = c;
        ctx.fillRect(x, y, 4, 4);
        ctx.fillStyle = rgb(255, 255, 255, 90 / 255);
        ctx.fillRect(x, y, 4, 1);
    });
}

function drawPointillism(ctx) {
    // Puntos de colores sueltos.
    for (const [x, y, r, c] of [[4, 4, 2.2, "#e85a4f"], [10, 3.5, 2.0, "#3f8edb"], [7.5, 8, 2.3, "#f2b82e"], [3.5, 11.5, 2.0, "#5cb55a"],
                                [12, 9.5, 2.1, "#9b59b6"], [9, 13, 1.8, "#e85a4f"]]) {
        ellipseAt(ctx, x - r, y - r, 2 * r, 2 * r);
        fillStroke(ctx, c, shadeHex(c, 1 / 1.4), 0.8);
    }
}

function drawStainedGlass(ctx) {
    // Cristales de colores con el emplomado negro.
    const a = [1.5, 1.5], b = [14.5, 1.5], c = [14.5, 14.5], d = [1.5, 14.5], m = [7, 6.5], n = [10.5, 10], e = [8, 1.5], f = [1.5, 9],
        g = [14.5, 7], h = [6, 14.5];
    for (const [pts, color] of [[[a, e, m, f], "#4f8fd8"], [[e, b, g, n, m], "#f4c44c"], [[f, m, n, h, d], "#e85a4f"], [[n, g, c, h], "#5cb55a"]]) {
        const xs = pts.map((p) => p[0]), ys = pts.map((p) => p[1]);
        poly(ctx, pts);
        ctx.fillStyle = linear(ctx, Math.min(...xs), Math.min(...ys), Math.max(...xs), Math.max(...ys), [[0, shadeHex(color, 1.4)], [1, color]]);
        ctx.fill();
        stroke(ctx, "#151515", 1.3, "round", "round");
    }
}

// Los del reproductor y otros botones del editor de GIF, con los trazados de Breeze que usa Kaint en
// C++ (antes eran caracteres como ⏮ ⏪ 🔊, que el teléfono pinta como emojis). Son SVG del color de
// lo que los rodea (currentColor): el editor de GIF es oscuro también con los temas claros, y
// dibujados con el color del texto del tema no se veían.
const breezePaths = {
    "media-playback-start": ["m2 2v12l12-6z"],
    "media-playback-pause": ["m2 2v12h4v-12zm8 0v12h4v-12z"],
    "media-skip-backward": ["m9 2v12l-7-6zm-7 6v6h-2v-12h2zm14-6v12l-7-6z"],
    "media-seek-backward": ["m8 2v12l-7-6zm7 0v12l-7-6z"],
    "media-playback-stop": ["m2 2h12v12h-12z"],
    "media-seek-forward": ["m8 2v12l7-6zm-7 0v12l7-6z"],
    "media-skip-forward": ["m7 2v12l7-6zm7 6v6h2v-12h-2zm-14-6v12l7-6z"],
    "audio-volume-high": ["m8 2-4 4v4l4 4h1v-12z", "m2 6v4h1v-4z",
                          "m10.128906 4.615234-.3300779.988282a3 3 0 0 1 1.2011719 2.396484 3 3 0 0 1 -1.2011719 2.396484l.3281249.984375a4 4 0 0 0 1.873047-3.380859 4 4 0 0 0 -1.871094-3.384766z",
                          "m9.9453125 2.332031-.1679687 1a5 5 0 0 1 3.2226562 4.667969 5 5 0 0 1 -3.2207031 4.671875l.1660156.998047a6 6 0 0 0 4.0546875-5.669922 6 6 0 0 0 -4.0546875-5.667969z"],
    "audio-volume-muted": ["m4 6.01563v3.98437l4 4h1v-2.984375z", "m2 6v4h1v-4z", "m8 2-1.990234 1.990234 2.990234 2.982422v-4.972656z",
                           ["m2 2.707107.707107-.707107 11.292893 11.267023-.707109.732975z", "#da4453"]],
    "document-edit": ["M 10.398438 2 L 5.2871094 7.1113281 L 2 10.398438 L 2 14 L 5.6015625 14 L 14 5.6015625 L 10.398438 2 z M 8.3496094 5.4902344 L 10.509766 7.6503906 L 7.3359375 10.826172 L 7.3359375 10.150391 L 6.3222656 10.171875 L 5.2871094 10.171875 L 5.2871094 9.1367188 L 5.2871094 8.5507812 L 6.7285156 7.1113281 L 8.3496094 5.4902344 z M 4.2734375 9.5644531 L 4.2734375 11.185547 L 5.3085938 11.185547 L 6.3007812 11.185547 L 6.3222656 11.837891 L 5.2421875 12.919922 L 3.8007812 12.919922 L 3.0800781 12.199219 L 3.0800781 10.757812 L 4.2734375 9.5644531 z"],
    "go-previous": ["M4.293 8l6 6 .707-.707L5.707 8 11 2.707 10.293 2l-6 6z"],
    // El «Guardar como» de Kaint (FileSaveDialog.js, 1.3.2): adelante, subir, las carpetas y los archivos.
    "go-next": ["M11.707 8l-6 6-.707-.707L10.293 8 5 2.707 5.707 2l6 6z"],
    "go-up": ["M8 4.293l6 6-.707.707L8 5.707 2.707 11 2 10.293l6-6z"],
    "folder": [["M1 2.5h5l1.5 2H15v9H1z", "#3daee9"], ["M1 5.5h14v1H1z", "#1d99f3"]],
    "folder-new": [["M1 2.5h5l1.5 2H15v9H1z", "#3daee9"], ["M7.5 6.5h1v2h2v1h-2v2h-1v-2h-2v-1h2z", "#ffffff"]],
    "folder-download": [["M1 2.5h5l1.5 2H15v9H1z", "#3daee9"], ["M7.5 6h1v3.3l1.15-1.15.7.7L8 11.2 5.65 8.85l.7-.7L7.5 9.3z", "#ffffff"]],
    "folder-pictures": [["M1 2.5h5l1.5 2H15v9H1z", "#3daee9"], ["M4 11.5l2.5-3 1.5 1.8 1.5-1.3 2.5 2.5z", "#ffffff"]],
    "folder-documents": [["M1 2.5h5l1.5 2H15v9H1z", "#3daee9"], ["M5 7h6v1H5zm0 2h6v1H5z", "#ffffff"]],
    "image-x-generic": ["M2 2.5h12v11H2zM3 3.5v9h10v-9z", "M4 11.5l3-4 2 2.5 1.5-1.5 2 3z", ["M11 6a1 1 0 1 1-2 0 1 1 0 0 1 2 0z", "#f67400"]],
};

function breezeSvg(name, size) {
    const ns = "http://www.w3.org/2000/svg";
    const svg = document.createElementNS(ns, "svg");
    svg.setAttribute("viewBox", "0 0 16 16");
    svg.setAttribute("width", size);
    svg.setAttribute("height", size);
    svg.setAttribute("class", "kicon");
    svg.dataset.icon = name;
    svg.dataset.size = size;
    for (const path of breezePaths[name]) {
        const [d, color] = Array.isArray(path) ? path : [path];
        const p = document.createElementNS(ns, "path");
        p.setAttribute("d", d);
        p.setAttribute("fill", color || "currentColor");
        svg.append(p);
    }
    return svg;
}

// Como imagen (menús, títulos de ventana): con el color del texto del tema.
function breezeUrl(name) {
    const paths = breezePaths[name].map((path) => {
        const [d, color] = Array.isArray(path) ? path : [path];
        return `<path d="${d}" fill="${color || foreground()}"/>`;
    });
    return `data:image/svg+xml,${encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16">${paths.join("")}</svg>`)}`;
}

// Las asas de las ventanas en el teléfono: dibujos de una línea del color del texto (antes, los
// iconos de colores de las ventanas, que en el teléfono parecían emojis). Los mismos que en C++
// (MobilePanels.cpp).
function handleStroke(ctx, width = 1.7) {
    ctx.strokeStyle = ctx.fillStyle = foreground();
    ctx.lineWidth = width;
    ctx.lineCap = "round";
    ctx.lineJoin = "round";
}

function drawHandleTools(ctx) {
    // Un pincel: el mango, la virola y la punta.
    handleStroke(ctx, 2.2);
    ctx.beginPath();
    ctx.moveTo(16.5, 3.5);
    ctx.lineTo(10.4, 9.6);
    ctx.stroke();
    ctx.lineWidth = 3.6;
    ctx.beginPath();
    ctx.moveTo(10.6, 9.4);
    ctx.lineTo(9.5, 10.5);
    ctx.stroke();
    ctx.beginPath();
    ctx.moveTo(8.7, 11);
    ctx.bezierCurveTo(6, 10.6, 4.4, 12.4, 4.4, 14.4);
    ctx.bezierCurveTo(4.4, 15.6, 3.8, 16.3, 3, 16.8);
    ctx.bezierCurveTo(6.2, 17.6, 9.6, 16.4, 9.9, 12.4);
    ctx.closePath();
    ctx.fill();
}

function drawHandleHistory(ctx) {
    // Un reloj con la flecha de volver atrás.
    handleStroke(ctx);
    const cx = 10.5, cy = 10, r = 6.5, rad = Math.PI / 180;
    ctx.beginPath();
    ctx.arc(cx, cy, r, 200 * rad, 520 * rad);
    ctx.stroke();
    const a = 200 * rad, px = cx + r * Math.cos(a), py = cy + r * Math.sin(a);
    const dx = Math.sin(a), dy = -Math.cos(a), nx = -dy, ny = dx;
    ctx.beginPath();
    ctx.moveTo(px - dx * 2.4, py - dy * 2.4);
    ctx.lineTo(px + dx * 0.8 + nx * 2.4, py + dy * 0.8 + ny * 2.4);
    ctx.lineTo(px + dx * 0.8 - nx * 2.4, py + dy * 0.8 - ny * 2.4);
    ctx.closePath();
    ctx.fill();
    ctx.beginPath();
    ctx.moveTo(cx, cy - 3.6);
    ctx.lineTo(cx, cy);
    ctx.lineTo(cx + 2.8, cy + 1.6);
    ctx.stroke();
}

function drawHandleLayers(ctx) {
    // Tres capas apiladas.
    handleStroke(ctx);
    ctx.beginPath();
    ctx.moveTo(10, 2.5);
    ctx.lineTo(17.5, 6.5);
    ctx.lineTo(10, 10.5);
    ctx.lineTo(2.5, 6.5);
    ctx.closePath();
    ctx.fill();
    for (const y of [10, 13.5]) {
        ctx.beginPath();
        ctx.moveTo(2.5, y);
        ctx.lineTo(10, y + 4);
        ctx.lineTo(17.5, y);
        ctx.stroke();
    }
}

function drawHandleColors(ctx) {
    // Una paleta: el contorno, el agujero del pulgar y tres manchas.
    handleStroke(ctx);
    ctx.beginPath();
    ctx.arc(10, 10, 7, 0, Math.PI * 2);
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(12.6, 12.8, 1.7, 0, Math.PI * 2);
    ctx.stroke();
    for (const [x, y] of [[6.6, 8.2], [9.6, 5.6], [13.2, 6.8]]) {
        ctx.beginPath();
        ctx.arc(x, y, 1.4, 0, Math.PI * 2);
        ctx.fill();
    }
}

const drawn = {
    "handle-tools": [20, drawHandleTools], "handle-history": [20, drawHandleHistory],
    "handle-layers": [20, drawHandleLayers], "handle-colors": [20, drawHandleColors],
    "effect-spherize": [16, drawSpherize], "effect-waves": [16, drawWaves], "effect-ordereddither": [16, drawOrderedDither],
    "effect-halftone": [16, drawHalftone], "effect-linocut": [16, drawLinocut], "effect-mosaic": [16, drawMosaic],
    "effect-pointillism": [16, drawPointillism], "effect-stainedglass": [16, drawStainedGlass],
    collab: [16, drawCollab],
    "object-locked": [16, drawLock],
    "eye-open": [16, (ctx) => drawEye(ctx, true)], "eye-closed": [16, (ctx) => drawEye(ctx, false)],
    "opt-accumulate:1": [16, (ctx) => drawAccumulate(ctx, true)], "opt-accumulate:0": [16, (ctx) => drawAccumulate(ctx, false)],
    rectangleselect: [20, drawRectSelect], ellipseselect: [20, drawEllipseSelect], lassoselect: [20, drawLasso],
    magicwand: [20, drawMagicWand], moveselectedpixels: [20, drawMove], moveselection: [20, drawMoveSelection],
    zoom: [20, drawZoom], eraser: [20, drawEraser], pencil: [20, drawPencil], colorpicker: [20, drawColorPicker],
    clonestamp: [20, drawCloneStamp], text: [20, drawTextTool], linecurve: [20, drawLineTool], shapes: [20, drawShapesTool],
    paintbrush: [20, drawBrush], paintbucket: [20, drawFill], recolor: [20, drawRecolor], gradient: [20, drawGradientTool],
    pan: [20, drawPan], "pan-grab": [20, drawPanGrab],
    magneticlasso: [20, drawMagneticLasso], objectselection: [20, drawObjectSelection], remove: [20, drawRemoveTool],
    patch: [20, drawPatchTool], healingbrush: [20, drawHealingBrush], spothealing: [20, drawSpotHealing],
    blurtool: [20, drawBlurTool], sharpentool: [20, drawSharpenTool], dodgetool: [20, drawDodgeTool], burntool: [20, drawBurnTool],
    "toolbar-cut": [16, drawCut], "toolbar-copy": [16, drawCopy], "toolbar-paste": [16, drawPaste],
    "toolbar-crop": [16, drawCrop], "toolbar-deselect": [16, drawDeselect],
};

// Las herramientas de PhotoCraft llevan la pieza de puzle verde de los complementos abajo a la
// derecha (como en Kaint): ocupa casi la mitad del icono (más pequeña apenas se veía), con sus dos
// salientes, un verde vivo con borde oscuro y un halo blanco que la separa del dibujo.
function puzzleBadge(ctx) {
    ctx.save();
    ctx.setLineDash([]);
    ctx.lineJoin = "round";
    ctx.lineCap = "round";
    // El cuadrado y los dos salientes se pintan por separado (unidos en un solo trazado, el borde
    // cruzaría la pieza por donde se juntan): primero el halo, luego el borde y al final el relleno.
    const parts = [
        () => ctx.roundRect(12.4, 12.4, 7.2, 7.2, 1.1),
        () => ctx.arc(16, 12.1, 1.75, 0, Math.PI * 2),
        () => ctx.arc(12.1, 16, 1.75, 0, Math.PI * 2),
    ];
    const each = (paint) => {
        for (const part of parts) {
            ctx.beginPath();
            part();
            paint();
        }
    };
    ctx.strokeStyle = "rgba(255,255,255,0.96)";
    ctx.lineWidth = 3;
    each(() => ctx.stroke());
    ctx.strokeStyle = rgb(20, 92, 38);
    ctx.lineWidth = 1.5;
    each(() => ctx.stroke());
    ctx.fillStyle = rgb(67, 196, 84);
    each(() => ctx.fill());
    // Un brillo arriba: se lee como una pieza y no como una mancha verde.
    ctx.fillStyle = "rgba(255,255,255,0.35)";
    ctx.beginPath();
    ctx.roundRect(13.6, 13.5, 4.8, 1.5, 0.7);
    ctx.fill();
    ctx.restore();
}

// Trazo de hormigas de las herramientas de PhotoCraft.
function dashed(ctx, color, width, dash, gap) {
    ctx.strokeStyle = color;
    ctx.lineWidth = width;
    ctx.lineCap = "butt";
    ctx.setLineDash([dash, gap]);
    ctx.stroke();
    ctx.setLineDash([]);
}

function drawMagneticLasso(ctx) {
    // El lazo de hormigas inclinado, su cuerda con el nudo y, abajo, un imán rojo.
    ctx.beginPath();
    ctx.ellipse(11.5, 6.6, 7, 4.6, -Math.PI / 12, 0, Math.PI * 2);
    ctx.fillStyle = rgb(215, 230, 246);
    ctx.fill();
    dashed(ctx, rgb(74, 134, 204), 1.3, 1.7, 1.5);
    ctx.lineCap = "round";
    ctx.lineJoin = "round";
    ctx.beginPath();
    ctx.arc(6.4, 10.6, 1.4, 0, Math.PI * 2);
    fillStroke(ctx, null, rgb(74, 134, 204), 1.5);
    ctx.beginPath();
    ctx.moveTo(5.4, 11.8);
    ctx.bezierCurveTo(5.1, 13.8, 4, 15.8, 2.2, 17.6);
    fillStroke(ctx, null, rgb(74, 134, 204), 1.5);
    ctx.lineCap = "butt";
    ctx.lineJoin = "miter";
    ctx.beginPath();
    ctx.moveTo(8.2, 12.2);
    ctx.lineTo(10.2, 12.2);
    ctx.lineTo(10.2, 15.2);
    ctx.arc(11.2, 15.2, 1, Math.PI, 0, true);
    ctx.lineTo(12.2, 12.2);
    ctx.lineTo(14.2, 12.2);
    ctx.lineTo(14.2, 15.2);
    ctx.arc(11.2, 15.2, 3, 0, Math.PI, false);
    ctx.closePath();
    fillStroke(ctx, rgb(220, 95, 85), rgb(168, 54, 46), 0.7);
    ctx.fillStyle = rgb(115, 122, 133);
    ctx.fillRect(8.2, 12.2, 2, 1.8);
    ctx.fillRect(12.2, 12.2, 2, 1.8);
    puzzleBadge(ctx);
}

function drawObjectSelection(ctx) {
    // Una persona (el objeto) dentro del recuadro de hormigas.
    ctx.beginPath();
    ctx.rect(2.5, 2.5, 14, 14);
    dashed(ctx, rgb(115, 122, 133), 1.1, 2, 1.6);
    ctx.beginPath();
    ctx.arc(9.5, 7.4, 2.6, 0, Math.PI * 2);
    fillStroke(ctx, rgb(91, 149, 214), rgb(63, 120, 186), 0.8);
    ctx.beginPath();
    ctx.moveTo(5.2, 15.4);
    ctx.arc(9.5, 15.4, 4.3, Math.PI, 0, false);
    ctx.closePath();
    fillStroke(ctx, rgb(91, 149, 214), rgb(63, 120, 186), 0.8);
    puzzleBadge(ctx);
}

// Destello de cuatro puntas centrado en (x, y) con brazos de 'r'.
function sparkle(ctx, x, y, r, fill, line) {
    const k = r * 0.3;
    ctx.beginPath();
    ctx.moveTo(x, y - r);
    ctx.quadraticCurveTo(x + k, y - k, x + r, y);
    ctx.quadraticCurveTo(x + k, y + k, x, y + r);
    ctx.quadraticCurveTo(x - k, y + k, x - r, y);
    ctx.quadraticCurveTo(x - k, y - k, x, y - r);
    ctx.closePath();
    fillStroke(ctx, fill, line, 0.6);
}

function drawRemoveTool(ctx) {
    // Un borrador mágico en diagonal (la punta clara abajo y el cuerpo turquesa, para no confundirlo
    // con la goma morada) y destellos: lo que toca desaparece.
    ctx.save();
    ctx.translate(7.8, 12.2);
    ctx.rotate(-Math.PI / 4);
    roundRect(ctx, -5.6, -2.8, 6.2, 5.6, 1.2);
    fillStroke(ctx, rgb(214, 240, 242), rgb(46, 140, 152), 0.9);
    roundRect(ctx, 0, -3.75, 6.25, 7.5, 1.9);
    fillStroke(ctx, rgb(63, 169, 181), rgb(36, 116, 128), 0.7);
    ctx.restore();
    sparkle(ctx, 15.2, 4.6, 3.4, rgb(233, 182, 100), rgb(173, 135, 74));
    sparkle(ctx, 4, 4.4, 1.8, rgb(233, 182, 100), rgb(173, 135, 74));
    puzzleBadge(ctx);
}

// Desenfocar, Enfocar, Sobreexponer y Subexponer (las de retoque de PhotoCraft; PdnIcons.cpp).
function drawBlurTool(ctx) {
    // Una gota de agua con un brillo.
    ctx.beginPath();
    ctx.moveTo(10, 2.2);
    ctx.bezierCurveTo(12.8, 6.6, 15.8, 9.6, 15.8, 12.6);
    ctx.bezierCurveTo(15.8, 16, 13.2, 18.2, 10, 18.2);
    ctx.bezierCurveTo(6.8, 18.2, 4.2, 16, 4.2, 12.6);
    ctx.bezierCurveTo(4.2, 9.6, 7.2, 6.6, 10, 2.2);
    ctx.closePath();
    fillStroke(ctx, rgb(128, 178, 232), rgb(46, 96, 160), 0.9);
    ctx.beginPath();
    ctx.arc(9, 13, 2.6, Math.PI * 0.75, Math.PI * 1.1);
    ctx.strokeStyle = rgb(236, 246, 255);
    ctx.lineWidth = 1.2;
    ctx.lineCap = "round";
    ctx.stroke();
    puzzleBadge(ctx);
}

function drawSharpenTool(ctx) {
    // Un triángulo afilado con su arista clara.
    ctx.beginPath();
    ctx.moveTo(10, 1.8);
    ctx.lineTo(16.6, 17.6);
    ctx.lineTo(3.4, 17.6);
    ctx.closePath();
    fillStroke(ctx, rgb(172, 180, 196), rgb(78, 84, 98), 0.9);
    ctx.beginPath();
    ctx.moveTo(10, 3.4);
    ctx.lineTo(6, 15.8);
    ctx.strokeStyle = rgb(244, 246, 250);
    ctx.lineWidth = 1;
    ctx.stroke();
    puzzleBadge(ctx);
}

function drawDodgeTool(ctx) {
    // Una paleta redonda con mango.
    ctx.beginPath();
    ctx.moveTo(12.6, 10.6);
    ctx.lineTo(17.4, 18);
    ctx.strokeStyle = rgb(90, 90, 96);
    ctx.lineWidth = 1.6;
    ctx.lineCap = "round";
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(8.8, 8, 6.2, 0, Math.PI * 2);
    fillStroke(ctx, rgb(250, 222, 120), rgb(70, 70, 76), 0.9);
    ctx.beginPath();
    ctx.arc(7.4, 6.6, 2, 0, Math.PI * 2);
    ctx.fillStyle = rgb(255, 246, 206);
    ctx.fill();
    puzzleBadge(ctx);
}

function drawBurnTool(ctx) {
    // Un círculo medio oscuro (la mano que tapa la luz).
    ctx.beginPath();
    ctx.arc(10, 10, 7.6, 0, Math.PI * 2);
    fillStroke(ctx, rgb(214, 160, 112), rgb(60, 48, 40), 0.9);
    ctx.beginPath();
    ctx.arc(10, 10, 7.6, Math.PI / 2, Math.PI * 1.5);
    ctx.closePath();
    fillStroke(ctx, rgb(110, 72, 44), rgb(60, 48, 40), 0.9);
    puzzleBadge(ctx);
}

function drawPatchTool(ctx) {
    // La zona de hormigas de donde sale el parche (arriba a la izquierda) y el parche cosido
    // encima, tapándola.
    ctx.save();
    ctx.beginPath();
    ctx.rect(0, 0, 20, 20);
    ctx.roundRect(4.4, 4.4, 12.8, 12.8, 2.4);
    ctx.clip("evenodd");
    ctx.beginPath();
    ctx.arc(5.6, 5.6, 4.6, 0, Math.PI * 2);
    ctx.fillStyle = rgb(215, 230, 246);
    ctx.fill();
    dashed(ctx, rgb(115, 122, 133), 1.1, 1.8, 1.5);
    ctx.restore();
    roundRect(ctx, 5.6, 5.6, 10.4, 10.4, 1.6);
    fillStroke(ctx, rgb(233, 182, 100), rgb(176, 125, 42), 0.8);
    roundRect(ctx, 7.2, 7.2, 7.2, 7.2, 0.8);
    dashed(ctx, rgb(75, 82, 92), 0.8, 1.8, 1.2);
    puzzleBadge(ctx);
}

// Una tirita en diagonal centrada en (x, y), de largo 'length' y ancho 'width'.
function bandage(ctx, x, y, length, width, holes) {
    ctx.save();
    ctx.translate(x, y);
    ctx.rotate(-Math.PI / 4);
    roundRect(ctx, -length / 2, -width / 2, length, width, width / 2);
    fillStroke(ctx, rgb(233, 182, 100), rgb(185, 130, 53), 0.8);
    const pad = width * 0.66;
    roundRect(ctx, -pad / 2, -pad / 2, pad, pad, 0.6);
    ctx.fillStyle = rgb(247, 226, 184);
    ctx.fill();
    if (holes) {
        ctx.fillStyle = rgb(201, 147, 67);
        for (const hx of [-length * 0.3, length * 0.3])
            for (const hy of [-1.1, 1.1]) {
                ctx.beginPath();
                ctx.arc(hx, hy, 0.45, 0, Math.PI * 2);
                ctx.fill();
            }
    }
    ctx.restore();
}

function drawHealingBrush(ctx) {
    // Una tirita grande en diagonal, con sus agujeros.
    bandage(ctx, 9.6, 9.6, 17.2, 7.2, true);
    puzzleBadge(ctx);
}

function drawSpotHealing(ctx) {
    // Una mancha roja en un círculo de hormigas (abajo a la izquierda) y una tirita pequeña arriba.
    ctx.beginPath();
    ctx.arc(6.4, 13.6, 4.2, 0, Math.PI * 2);
    dashed(ctx, rgb(115, 122, 133), 1.1, 1.6, 1.4);
    ctx.beginPath();
    ctx.arc(6.4, 13.6, 1.6, 0, Math.PI * 2);
    fillStroke(ctx, rgb(220, 95, 85), rgb(170, 60, 52), 0.6);
    bandage(ctx, 13.6, 6.2, 10.6, 5, false);
    puzzleBadge(ctx);
}

function painterFor(name) {
    if (drawn[name])
        return { design: drawn[name][0], paint: drawn[name][1] };
    if (name.startsWith("opt-")) {
        const [kind, ...args] = name.slice(4).split(":");
        if (options[kind])
            return { design: 32, paint: (ctx) => options[kind](ctx, ...args) };
    }
    return null;
}

function paintCanvas(canvas) {
    const painter = painterFor(canvas.dataset.icon);
    if (!painter)
        return;
    const size = Number(canvas.dataset.size);
    const dpr = window.devicePixelRatio || 1;
    canvas.width = Math.round(size * dpr);
    canvas.height = Math.round(size * dpr);
    const ctx = canvas.getContext("2d", { willReadFrequently: true });
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    ctx.clearRect(0, 0, canvas.width, canvas.height);
    ctx.scale(canvas.width / painter.design, canvas.height / painter.design);
    painter.paint(ctx);
}

// Iconos con su propia imagen (los de los efectos de los complementos).
const customIcons = new Map();
export function setCustomIcon(name, url) {
    if (url)
        customIcons.set(name, url);
    else
        customIcons.delete(name);
}

// Lo que puede cambiar un paquete de iconos (el editor de paquetes): carpeta, archivo (sin
// extensión) y los nombres de Kaint que lo usan.
export function packSlots() {
    const slots = new Map();
    const add = (file, name) => {
        if (!file || file.endsWith(".svg"))
            return;
        const slot = slots.get(file) || { folder: "icons", file, names: [] };
        if (!slot.names.includes(name))
            slot.names.push(name);
        slots.set(file, slot);
    };
    for (const [name, file] of Object.entries(files))
        add(file, name);
    for (const [name, file] of Object.entries(toolFiles))
        add(file, name);
    const list = [...slots.values()].sort((a, b) => (a.file < b.file ? -1 : a.file > b.file ? 1 : 0));
    list.push({ folder: "cursors", file: "hand_open_cursor", names: ["pan"] }, { folder: "cursors", file: "hand_closed_cursor", names: ["pan-grab"] });
    return list;
}

// El icono de Kaint de un archivo de paquete (sin el paquete activo): la URL de su PNG o su dibujo.
export function originalPackUrl(folder, file, size = 48) {
    if (folder === "icons") {
        const name = Object.keys(files).find((k) => files[k] === file);
        if (name)
            return `assets/icons/${file}.png`;
    }
    const name = folder === "cursors" ? (file === "hand_closed_cursor" ? "pan-grab" : "pan")
                                      : Object.keys(toolFiles).find((k) => toolFiles[k] === file);
    const painter = name && painterFor(name);
    if (!painter)
        return "";
    const canvas = document.createElement("canvas");
    canvas.width = canvas.height = size;
    const ctx = canvas.getContext("2d");
    ctx.scale(size / painter.design, size / painter.design);
    painter.paint(ctx);
    return canvas.toDataURL("image/png");
}

export function hasIcon(name) {
    return !!(files[name] || painterFor(name) || customIcons.has(name));
}

// El PNG de un paquete de iconos que sustituye al dibujo de una herramienta, si lo trae.
function packedTool(name) {
    return toolFiles[name] ? IconPacks.file("icons", toolFiles[name]) : null;
}

// Un icono de 'size' px: <img> para los PNG y <canvas> para los dibujados.
export function icon(name, size = 16) {
    if (breezePaths[name] && !customIcons.has(name))
        return breezeSvg(name, size);
    if (files[name] || packedTool(name) || customIcons.has(name)) {
        const img = document.createElement("img");
        img.className = "kicon";
        img.dataset.icon = name;
        img.dataset.size = size;
        img.src = iconUrl(name);
        img.width = img.height = size;
        img.alt = "";
        img.draggable = false;
        return img;
    }
    if (painterFor(name)) {
        const canvas = document.createElement("canvas");
        canvas.className = "kicon";
        canvas.dataset.icon = name;
        canvas.dataset.size = size;
        canvas.style.width = canvas.style.height = `${size}px`;
        paintCanvas(canvas);
        return canvas;
    }
    const empty = document.createElement("span");
    empty.className = "kicon";
    empty.style.width = empty.style.height = `${size}px`;
    return empty;
}

export function iconUrl(name, size = 24) {
    if (customIcons.has(name))
        return customIcons.get(name);
    if (breezePaths[name])
        return breezeUrl(name);
    const packed = files[name] ? IconPacks.file("icons", files[name]) : packedTool(name);
    if (packed)
        return packed;
    if (files[name])
        return `assets/icons/${files[name]}${files[name].endsWith(".svg") ? "" : ".png"}`;
    const canvas = icon(name, size);
    return canvas.toDataURL ? canvas.toDataURL() : "";
}

// Vuelve a pintar los iconos (otros colores, otro tema u otro paquete de iconos): los dibujados
// se repintan y, si un paquete cambia un dibujo por su PNG (o al revés), se sustituye el elemento.
export function refreshIcons(root = document) {
    for (const element of root.querySelectorAll(".kicon[data-icon]")) {
        const name = element.dataset.icon, wantsImage = !!(files[name] || packedTool(name) || customIcons.has(name));
        if (wantsImage && element.tagName === "IMG")
            element.src = iconUrl(name);
        else if (!wantsImage && element.tagName === "CANVAS")
            paintCanvas(element);
        else
            element.replaceWith(icon(name, Number(element.dataset.size) || 16));
    }
}

window.addEventListener("kaint-iconpack", () => {
    for (const key of Object.keys(cursorCache))
        delete cursorCache[key];
    refreshIcons();
});

// Cursores de Paint.NET en pixel art (Configuración > Interfaz de usuario > Cursores): los de
// assets/cursors, los mismos que Kaint (data/cursors), con su punto activo y la versión 2× para
// las pantallas de alta densidad (sin suavizar).
const pixelHotSpots = {
    cross: [8, 8], rectselect: [8, 14], ellipseselect: [8, 14], magicwand: [8, 8], paintbucket: [19, 20],
    pencil: [1, 14], colorpicker: [1, 14], text: [4, 9], zoom: [7, 7], eraser: [8, 14], clonestamp: [8, 14],
    recolor: [8, 14], "hand-open": [9, 9], "hand-closed": [9, 9],
};
const pdnToolCursors = {
    rectangleselect: "rectselect", lassoselect: "cross", ellipseselect: "ellipseselect", zoom: "zoom", magicwand: "magicwand",
    paintbucket: "paintbucket", gradient: "cross", paintbrush: "cross", eraser: "eraser", pencil: "pencil",
    colorpicker: "colorpicker", clonestamp: "clonestamp", recolor: "recolor", text: "text", linecurve: "cross", shapes: "cross",
    magneticlasso: "cross", objectselection: "rectselect", remove: "cross", patch: "cross", healingbrush: "cross", spothealing: "cross",
    blurtool: "cross", sharpentool: "cross", dodgetool: "cross", burntool: "cross",
};

export function pdnCursors() {
    return Settings.get("cursorStyle") === 1;
}

// Como en Kaint, los de Paint.NET algo más grandes que el original (un 25 %), ampliados sin
// suavizar para que cada píxel siga nítido. Las imágenes se cargan al empezar; hasta entonces, las
// originales.
const pixelImages = {}, scaledPixelCursors = {};
for (const name of Object.keys(pixelHotSpots)) {
    pixelImages[name] = new Image();
    pixelImages[name].src = `assets/cursors/${name}.png`;
}

export function pixelCursor(name, fallback = "crosshair") {
    const [x, y] = pixelHotSpots[name] || [8, 8];
    const dpr = window.devicePixelRatio || 1, scale = Math.round(dpr * 1.25 * 4) / 4, img = pixelImages[name];
    if (img?.complete && img.naturalWidth) {
        const key = `${name}/${scale}`;
        if (!scaledPixelCursors[key]) {
            const canvas = document.createElement("canvas");
            canvas.width = Math.round(img.naturalWidth * scale);
            canvas.height = Math.round(img.naturalHeight * scale);
            const ctx = canvas.getContext("2d");
            ctx.imageSmoothingEnabled = false;
            ctx.drawImage(img, 0, 0, canvas.width, canvas.height);
            scaledPixelCursors[key] = canvas.toDataURL();
        }
        return `-webkit-image-set(url(${scaledPixelCursors[key]}) ${dpr}x) ${Math.round((x * scale) / dpr)} ${Math.round((y * scale) / dpr)}, ${fallback}`;
    }
    return `-webkit-image-set(url(assets/cursors/${name}.png) 1x, url(assets/cursors/${name}@2x.png) 2x) ${x} ${y}, ${fallback}`;
}

// El cursor de Paint.NET de una herramienta (las dos de mover usan el de mover del sistema), o null
// con los cursores de Kaint.
export function toolPixelCursor(id) {
    if (!pdnCursors())
        return null;
    if (id === "moveselectedpixels" || id === "moveselection")
        return "move";
    return pdnToolCursors[id] ? pixelCursor(pdnToolCursors[id]) : null;
}

// Cursor de la mano (abierta o agarrando), dibujado como el icono de la herramienta.
const cursorCache = {};
export function handCursor(grabbing) {
    if (pdnCursors())
        return pixelCursor(grabbing ? "hand-closed" : "hand-open", grabbing ? "grabbing" : "grab");
    const key = grabbing ? "pan-grab" : "pan";
    const packed = IconPacks.file("cursors", grabbing ? "hand_closed_cursor" : "hand_open_cursor");
    if (packed)
        return `url(${packed}) 12 12, ${grabbing ? "grabbing" : "grab"}`;
    if (!cursorCache[key]) {
        const canvas = document.createElement("canvas");
        canvas.width = canvas.height = 24;
        const ctx = canvas.getContext("2d");
        ctx.scale(24 / 20, 24 / 20);
        (grabbing ? drawPanGrab : drawPan)(ctx);
        cursorCache[key] = `url(${canvas.toDataURL()}) 12 12, ${grabbing ? "grabbing" : "grab"}`;
    }
    return cursorCache[key];
}

// Punta de cada icono de herramienta en su rejilla de 20 px (como toolCursor de Kaint).
const cursorTips = {
    rectangleselect: [3, 3], ellipseselect: [3, 3], lassoselect: [12.2, 18.6], magicwand: [15.5, 4],
    moveselectedpixels: [2, 1], moveselection: [2, 1], zoom: [8, 8], paintbucket: [4, 18.6], gradient: [2.4, 2.4],
    paintbrush: [2.4, 18.4], eraser: [3.1, 14.8], pencil: [2, 18], colorpicker: [2.2, 17.8], clonestamp: [10, 17.2],
    recolor: [6, 14], linecurve: [3.4, 16.4], shapes: [1.6, 2.8],
    magneticlasso: [2.2, 17.6], objectselection: [2.5, 2.5], remove: [3.8, 16.2], patch: [5.6, 5.6], healingbrush: [9.6, 9.6],
    spothealing: [6.4, 13.6], blurtool: [10, 12], sharpentool: [10, 2], dodgetool: [8.8, 8], burntool: [10, 10],
};
const kCursor = 20;

// Imagen del icono a 'px' píxeles (el del paquete de iconos, si lo trae, o el dibujado).
function cursorImage(name, px) {
    const canvas = document.createElement("canvas");
    canvas.width = canvas.height = px;
    const painter = painterFor(name);
    if (painter) {
        const ctx = canvas.getContext("2d");
        ctx.scale(px / painter.design, px / painter.design);
        painter.paint(ctx);
    }
    return canvas.toDataURL();
}

// Cursor con el icono actual de una herramienta, del tamaño del puntero y con el punto activo en
// su punta; nítido también en pantallas de alta densidad.
export function iconCursor(name, hx = null, hy = null, fallback = "crosshair") {
    const tip = cursorTips[name] || [10, 10];
    const x = hx ?? Math.round((tip[0] * kCursor) / 20), y = hy ?? Math.round((tip[1] * kCursor) / 20);
    const packed = packedTool(name);
    if (packed)
        return `url(${packed}) ${x} ${y}, ${fallback}`;
    const key = `${name}/${primary ? css(primary) : ""}/${secondary ? css(secondary) : ""}`;
    if (!cursorCache[key])
        cursorCache[key] = { one: cursorImage(name, kCursor), two: cursorImage(name, kCursor * 2) };
    const c = cursorCache[key];
    return `-webkit-image-set(url(${c.one}) 1x, url(${c.two}) 2x) ${x} ${y}, ${fallback}`;
}

// Cursor de los pinceles con su contorno: el círculo del tamaño del pincel ('r' en píxeles CSS)
// alrededor del punto activo y el icono con la punta en el centro. Lo mueve el sistema, así que
// sigue al ratón sin el retraso de volver a dibujar el lienzo. Si no cabe en un cursor (128 px),
// devuelve null y el contorno se dibuja en el lienzo. Devuelve el cursor y la mitad de su lado.
export function outlineCursor(name, r) {
    const tip = cursorTips[name] || [10, 10];
    r = Math.round(r * 2) / 2;
    const half = Math.ceil(Math.max(r + 1.5, tip[0], kCursor - tip[0], tip[1], kCursor - tip[1]));
    if (2 * half > 128)
        return null;
    const key = `outline/${name}/${r}/${primary ? css(primary) : ""}/${secondary ? css(secondary) : ""}/${packedTool(name) || ""}`;
    if (!cursorCache[key]) {
        const packed = packedTool(name), img = packed && packImage(packed);
        const draw = (scale) => {
            const canvas = document.createElement("canvas");
            canvas.width = canvas.height = 2 * half * scale;
            const ctx = canvas.getContext("2d");
            ctx.scale(scale, scale);
            // Como el contorno que se dibujaba en el lienzo: blanco por fuera y negro por dentro.
            for (const [color, radius] of [["rgba(255,255,255,0.75)", r + 1], ["rgba(0,0,0,0.75)", r]]) {
                ctx.beginPath();
                ctx.arc(half, half, radius, 0, Math.PI * 2);
                ctx.strokeStyle = color;
                ctx.lineWidth = 1;
                ctx.stroke();
            }
            ctx.translate(half - tip[0], half - tip[1]);
            if (img) {
                ctx.drawImage(img, 0, 0, kCursor, kCursor);
            } else {
                const painter = painterFor(name);
                if (painter) {
                    ctx.scale(kCursor / painter.design, kCursor / painter.design);
                    painter.paint(ctx);
                }
            }
            return canvas.toDataURL();
        };
        cursorCache[key] = { css: `-webkit-image-set(url(${draw(1)}) 1x, url(${draw(2)}) 2x) ${half} ${half}, crosshair`, half };
    }
    return cursorCache[key];
}

// Imágenes de los iconos de paquete para dibujarlas en los cursores: hasta que cargan se usa el
// icono dibujado y luego se avisa para rehacer el cursor.
const packImages = new Map();
function packImage(url) {
    let img = packImages.get(url);
    if (!img) {
        img = new Image();
        img.onload = () => {
            for (const key of Object.keys(cursorCache))
                if (key.startsWith("mini/") || key.startsWith("outline/"))
                    delete cursorCache[key];
            window.dispatchEvent(new Event("kaint-cursor"));
        };
        img.src = url;
        packImages.set(url, img);
    }
    return img.complete && img.naturalWidth ? img : null;
}

// Puntero normal (la flecha o, con 'ibeam', la I del texto) con el icono 'name' en miniatura al
// lado, en una rejilla de 28 px; 'scale' da la versión de alta densidad.
function miniCursorImage(name, ibeam, scale) {
    const canvas = document.createElement("canvas");
    canvas.width = canvas.height = 28 * scale;
    const ctx = canvas.getContext("2d");
    ctx.scale(scale, scale);
    ctx.save();
    ctx.translate(0.5, 0.5);
    if (ibeam) {
        const trace = () => {
            ctx.beginPath();
            ctx.moveTo(1, 1); ctx.quadraticCurveTo(4, 1, 4, 3); ctx.quadraticCurveTo(4, 1, 7, 1);
            ctx.moveTo(4, 3); ctx.lineTo(4, 13);
            ctx.moveTo(1, 15); ctx.quadraticCurveTo(4, 15, 4, 13); ctx.quadraticCurveTo(4, 15, 7, 15);
        };
        ctx.lineCap = "round";
        for (const [color, width] of [["#fff", 3], ["#000", 1]]) {
            trace();
            stroke(ctx, color, width, "round", "round");
        }
    } else {
        ctx.beginPath();
        for (const [x, y] of [[0, 0], [0, 16], [4, 12], [7, 18], [9, 17], [6, 11], [11, 11]])
            ctx.lineTo(x, y);
        ctx.closePath();
        ctx.fillStyle = "#fff";
        ctx.fill();
        stroke(ctx, "#000", 1);
    }
    ctx.restore();
    const [ix, iy] = ibeam ? [9, 11] : [12, 13];
    ctx.translate(ix, iy);
    drawMini(ctx, name, kMini);
    return canvas.toDataURL();
}

// Lado de la miniatura junto al puntero.
const kMini = 14;

// La miniatura de 'name' de 'side' px desde (0, 0): el icono de la herramienta o, con Formas, la
// figura elegida.
function drawMini(ctx, name, side) {
    if (name.startsWith("opt-shape:")) {
        // La figura elegida, en negro con borde blanco para verse sobre cualquier imagen.
        for (const [color, width] of [["#fff", 3], ["#000", 1.2]]) {
            ctx.beginPath();
            shapePath(ctx, name.slice(10), 1, 2, side - 2, side - 4, 2.5);
            stroke(ctx, color, width, "round", "round");
        }
        return;
    }
    const packed = packedTool(name), img = packed && packImage(packed);
    if (img) {
        ctx.drawImage(img, 0, 0, side, side);
    } else {
        const painter = painterFor(name);
        if (painter) {
            ctx.scale(side / painter.design, side / painter.design);
            painter.paint(ctx);
        }
    }
}

// La miniatura que acompaña al puntero del sistema (la dibuja el lienzo en 'canvas').
export function paintMini(canvas, name) {
    const dpr = window.devicePixelRatio || 1;
    canvas.width = canvas.height = Math.round(kMini * dpr);
    canvas.style.width = canvas.style.height = `${kMini}px`;
    const ctx = canvas.getContext("2d");
    ctx.scale(dpr, dpr);
    drawMini(ctx, name, kMini);
}

// Como en Paint.NET: el puntero se sigue viendo y la herramienta va a su lado en miniatura (la
// selección, el degradado, la línea, el texto y las figuras). Con el puntero del sistema
// (Configuración), el cursor es la flecha o la I del sistema y la miniatura va aparte, junto a
// él: los navegadores no dejan leer la imagen del cursor del sistema para dibujarla al lado.
export function miniCursor(name, ibeam = false) {
    if (Settings.get("systemPointer") !== false) {
        const system = new String(ibeam ? "text" : "default");
        system.mini = { name, ibeam };
        return system;
    }
    const key = `mini/${ibeam ? "i" : "a"}/${name}/${primary ? css(primary) : ""}/${secondary ? css(secondary) : ""}`;
    if (!cursorCache[key])
        cursorCache[key] = { one: miniCursorImage(name, ibeam, 1), two: miniCursorImage(name, ibeam, 2) };
    const c = cursorCache[key], [x, y] = ibeam ? [4, 8] : [0, 0];
    return `-webkit-image-set(url(${c.one}) 1x, url(${c.two}) 2x) ${x} ${y}, ${ibeam ? "text" : "default"}`;
}

// Flecha curva de girar (como la de paint.js): 'angle' es la dirección, en radianes, desde el
// puntero hacia el centro del giro.
// Cursor de girar, como el de Paint.NET (rotateCursor de Kaint): detrás, la flecha doble curva y,
// delante, la mano (agarrando mientras se gira). La flecha es un trozo de circunferencia alrededor
// del centro del giro que pasa un poco por fuera del puntero: sus puntas asoman a los lados de la
// mano y siguen al puntero al girar.
export function rotateCursor(angle, grabbing = false) {
    const steps = 72, index = ((Math.round((angle / (2 * Math.PI)) * steps) % steps) + steps) % steps;
    // Con los cursores de Paint.NET, su mano pixelada (si ya está cargada) en vez de la de Kaint.
    const pixelHand = pdnCursors() ? pixelImages[grabbing ? "hand-closed" : "hand-open"] : null;
    const usePixelHand = !!(pixelHand?.complete && pixelHand.naturalWidth);
    const key = `rotate/${index}/${grabbing ? 1 : 0}/${usePixelHand ? "pdn" : "kaint"}`;
    if (!cursorCache[key]) {
        const a = (index * 2 * Math.PI) / steps;
        const draw = (scale) => {
            const side = 40 * scale, canvas = document.createElement("canvas");
            canvas.width = canvas.height = side;
            const ctx = canvas.getContext("2d");
            ctx.translate(side / 2, side / 2);
            ctx.scale(scale, scale);
            // 'a' apunta del puntero al centro del giro; la mitad del arco queda 'offset' más allá.
            const radius = 26, offset = 6, half = (34 * Math.PI) / 180;
            const cx = Math.cos(a) * (radius - offset), cy = Math.sin(a) * (radius - offset);
            const middle = a + Math.PI, start = middle - half, end = middle + half;
            const on = (t) => [cx + Math.cos(t) * radius, cy + Math.sin(t) * radius];
            const trace = () => {
                ctx.beginPath();
                ctx.arc(cx, cy, radius, start, end);
                for (const [t, d] of [[start, -1], [end, 1]]) {
                    const [tx, ty] = on(t), gx = d * -Math.sin(t), gy = d * Math.cos(t), nx = -gy, ny = gx;
                    const bx = tx - gx * 4, by = ty - gy * 4;
                    ctx.moveTo(bx + nx * 2.75, by + ny * 2.75);
                    ctx.lineTo(tx, ty);
                    ctx.lineTo(bx - nx * 2.75, by - ny * 2.75);
                }
            };
            ctx.lineCap = ctx.lineJoin = "round";
            trace();
            ctx.strokeStyle = "#fff";
            ctx.lineWidth = 3;
            ctx.stroke();
            trace();
            ctx.strokeStyle = "#000";
            ctx.lineWidth = 1;
            ctx.stroke();
            // La mano encima, con su punto activo (el centro) en el del cursor.
            if (usePixelHand) {
                const [hx, hy] = pixelHotSpots[grabbing ? "hand-closed" : "hand-open"];
                const z = 1.25;
                ctx.imageSmoothingEnabled = false;
                ctx.drawImage(pixelHand, -hx * z, -hy * z, pixelHand.naturalWidth * z, pixelHand.naturalHeight * z);
                return canvas.toDataURL();
            }
            ctx.translate(-12, -12);
            ctx.scale(24 / 20, 24 / 20);
            (grabbing ? drawPanGrab : drawPan)(ctx);
            return canvas.toDataURL();
        };
        cursorCache[key] = `-webkit-image-set(url(${draw(1)}) 1x, url(${draw(2)}) 2x) 20 20, alias`;
    }
    return cursorCache[key];
}

// Estrella naranja de ocho rayos de las imágenes con cambios sin guardar (como Paint.NET).
export function unsavedStar(size = 12) {
    const dpr = window.devicePixelRatio || 1, canvas = document.createElement("canvas");
    canvas.width = canvas.height = Math.round(size * dpr);
    canvas.style.width = canvas.style.height = `${size}px`;
    const ctx = canvas.getContext("2d");
    const px = size * dpr, scale = px / 32, c = px / 2;
    ctx.lineCap = "butt";
    for (const [color, width] of [["#fff", 8], ["#ffa500", 3]]) {
        ctx.strokeStyle = color;
        ctx.lineWidth = width * scale;
        ctx.beginPath();
        for (let i = 0; i < 8; ++i) {
            const r = (i * 2 * Math.PI) / 8;
            ctx.moveTo(c, c);
            ctx.lineTo(c + c * Math.sin(r), c + c * Math.cos(r));
        }
        ctx.stroke();
    }
    ctx.fillStyle = "#fff";
    ctx.beginPath();
    ctx.arc(c, c, 3 * scale, 0, Math.PI * 2);
    ctx.fill();
    return canvas;
}

// Marcas de la pestaña de una imagen de la sesión colaborativa: las dos personas (en lugar de la
// estrella), la corona (la imagen del anfitrión) y el equipo (la copia propia del invitado), con
// contorno blanco para que se vean sobre cualquier miniatura. state: 0 gris (sin copia), 1 amarillo
// (sin guardar o atrasada), 2 verde (guardada o al día).
export const collabMarkColor = (state) => ["#9a9a9a", "#f2b800", "#2ea843"][state] || "#9a9a9a";

function markCanvas(size, paint) {
    const dpr = window.devicePixelRatio || 1, canvas = document.createElement("canvas");
    canvas.width = canvas.height = Math.round(size * dpr);
    canvas.style.width = canvas.style.height = `${size}px`;
    const ctx = canvas.getContext("2d");
    ctx.scale((size * dpr) / 16, (size * dpr) / 16);
    paint(ctx);
    return canvas;
}

// Un color más oscuro (el borde de las marcas).
function darker(hex, f = 0.6) {
    const n = parseInt(hex.slice(1), 16);
    return `rgb(${Math.round((n >> 16) * f)}, ${Math.round(((n >> 8) & 255) * f)}, ${Math.round((n & 255) * f)})`;
}

export function collabMark(size = 12) {
    return markCanvas(size, (ctx) => {
        ctx.fillStyle = "rgba(255, 255, 255, 0.85)";
        ctx.beginPath();
        ctx.roundRect(-0.5, 0.5, 17, 16, 3);
        ctx.fill();
        drawCollab(ctx);
    });
}

export function crownMark(state, size = 12) {
    const fill = collabMarkColor(state);
    return markCanvas(size, (ctx) => {
        const path = new Path2D();
        path.moveTo(1.5, 5);
        path.lineTo(4.8, 8.4);
        path.lineTo(8, 2.5);
        path.lineTo(11.2, 8.4);
        path.lineTo(14.5, 5);
        path.lineTo(13.2, 12.2);
        path.lineTo(2.8, 12.2);
        path.closePath();
        path.rect(2.8, 12.6, 10.4, 1.9);
        ctx.lineJoin = ctx.lineCap = "round";
        ctx.strokeStyle = "#fff";
        ctx.lineWidth = 3;
        ctx.stroke(path);
        ctx.fillStyle = fill;
        ctx.fill(path);
        ctx.strokeStyle = darker(fill);
        ctx.lineWidth = 1;
        ctx.stroke(path);
    });
}

export function computerMark(state, size = 12) {
    const fill = collabMarkColor(state);
    return markCanvas(size, (ctx) => {
        const path = new Path2D();
        path.roundRect(1.5, 2, 13, 9, 1.2);
        path.moveTo(6.4, 11);
        path.lineTo(9.6, 11);
        path.lineTo(10.2, 13.2);
        path.lineTo(11.8, 13.2);
        path.lineTo(11.8, 14.5);
        path.lineTo(4.2, 14.5);
        path.lineTo(4.2, 13.2);
        path.lineTo(5.8, 13.2);
        path.closePath();
        ctx.lineJoin = ctx.lineCap = "round";
        ctx.strokeStyle = "#fff";
        ctx.lineWidth = 3;
        ctx.stroke(path);
        ctx.fillStyle = fill;
        ctx.fill(path);
        ctx.strokeStyle = darker(fill);
        ctx.lineWidth = 1;
        ctx.stroke(path);
        // La pantalla, un poco más clara.
        ctx.fillStyle = "rgba(255, 255, 255, 0.3)";
        ctx.fillRect(3, 3.5, 10, 6);
    });
}
