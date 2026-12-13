// Dock UI for WPF: switches the game's accent colour at runtime.
//
// The accent is the one colour that belongs to a game; the glass, type and every other colour
// are shared (docs/STYLE.md). A launcher calls SetAccent at startup, and again whenever the game
// it is building or launching changes. Everything accent-coloured in DockTheme.xaml (and any
// launcher XAML that uses {DynamicResource Dock.Accent...}) follows, with a short eased fade.
//
// Add this file to the launcher project next to DockTheme.xaml.

using System;
using System.Windows;
using System.Windows.Data;
using System.Windows.Media;
using System.Windows.Media.Animation;

namespace DockUi;

public static class DockTheme
{
    // The in-game default (dock::Theme::accent).
    public static readonly Color DefaultAccent = Color.FromRgb(0x5C, 0xCC, 0xFF);

    public static Color Accent { get; private set; } = DefaultAccent;

    /// <summary>The game's folder, where SetAccent leaves the accent for the game's own panels
    /// (dock-theme.ini, read by dock::LauncherAccent). The launcher's folder by default, since a
    /// launcher ships next to its game; null to keep the accent to the launcher.</summary>
    public static string? GameFolder { get; set; } = AppContext.BaseDirectory;

    // Alpha of the accent glass on the main button, and of the glow in a tinted card's corner.
    const byte GlassAlpha = 0xB8;  // 72%, the same see-through as the glass body
    const byte GlowAlpha = 0x30;

    static readonly Color DarkText = Color.FromRgb(0x0B, 0x0E, 0x13);
    static readonly Color LightText = Color.FromRgb(0xF2, 0xF5, 0xFA);

    // The accent colours live on one animatable object; the brushes in the resources bind
    // their colour to it. A bound brush can't be frozen, so ResourceDictionary leaves it live,
    // and fading the object's colours updates every brush at once.
    static AccentState? state_;

    /// <summary>Sets the game's colour. Call on the UI thread.</summary>
    /// <param name="accent">The game's accent; its alpha is ignored.</param>
    /// <param name="animate">Fade from the current accent (0.35 s, eased out).</param>
    public static void SetAccent(Color accent, bool animate = true)
    {
        accent.A = 0xFF;
        var resources = Application.Current?.Resources
            ?? throw new InvalidOperationException("DockTheme.SetAccent needs a running Application.");
        var state = EnsureBrushes(resources);

        var duration = animate ? TimeSpan.FromSeconds(0.35) : TimeSpan.Zero;
        Fade(state, AccentState.AccentProperty, accent, duration);
        Fade(state, AccentState.GlassProperty, WithAlpha(accent, GlassAlpha), duration);
        Fade(state, AccentState.OnAccentProperty, TextOn(accent), duration);
        Fade(state, AccentState.TextProperty, AccentText(accent), duration);
        Fade(state, AccentState.GlowProperty, WithAlpha(accent, GlowAlpha), duration);
        Fade(state, AccentState.GlowEdgeProperty, WithAlpha(accent, 0), duration);

        resources["Dock.AccentColor"] = accent;
        Accent = accent;
        ShareWithGame(accent);
    }

    // Writes "accent=#RRGGBB" for the game, only when it changes. A read-only install folder
    // just means the game keeps its own accent.
    static void ShareWithGame(Color accent)
    {
        if (string.IsNullOrEmpty(GameFolder)) return;
        try
        {
            var path = System.IO.Path.Combine(GameFolder, "dock-theme.ini");
            var text = $"; Written by the launcher: the game's panels take this accent.\naccent=#{accent.R:X2}{accent.G:X2}{accent.B:X2}\n";
            if (System.IO.File.Exists(path) && System.IO.File.ReadAllText(path) == text) return;
            System.IO.File.WriteAllText(path, text);
        }
        catch (Exception e) when (e is System.IO.IOException or UnauthorizedAccessException)
        {
        }
    }

    /// <summary>Parses "#RRGGBB" (or "RRGGBB") for accents read from config files.</summary>
    public static Color ParseAccent(string hex) =>
        (Color)ColorConverter.ConvertFromString(hex.StartsWith('#') ? hex : "#" + hex);

    static AccentState EnsureBrushes(ResourceDictionary resources)
    {
        if (state_ != null)
        {
            return state_;
        }
        // Start from whatever is showing now (the XAML defaults), so the first fade is smooth.
        Color current = resources["Dock.AccentColor"] is Color c ? c : DefaultAccent;
        var state = new AccentState();
        state.SetValue(AccentState.AccentProperty, current);
        state.SetValue(AccentState.GlassProperty, WithAlpha(current, GlassAlpha));
        state.SetValue(AccentState.OnAccentProperty, TextOn(current));
        state.SetValue(AccentState.TextProperty, AccentText(current));
        state.SetValue(AccentState.GlowProperty, WithAlpha(current, GlowAlpha));
        state.SetValue(AccentState.GlowEdgeProperty, WithAlpha(current, 0));

        var glow = new RadialGradientBrush
        {
            Center = new Point(0.18, 0.12),
            GradientOrigin = new Point(0.18, 0.12),
            RadiusX = 0.75,
            RadiusY = 1.1,
        };
        glow.GradientStops.Add(Bound(new GradientStop { Offset = 0 }, GradientStop.ColorProperty, state, AccentState.GlowProperty));
        glow.GradientStops.Add(Bound(new GradientStop { Offset = 1 }, GradientStop.ColorProperty, state, AccentState.GlowEdgeProperty));

        resources["Dock.Accent"] = Bound(new SolidColorBrush(), SolidColorBrush.ColorProperty, state, AccentState.AccentProperty);
        resources["Dock.AccentGlass"] = Bound(new SolidColorBrush(), SolidColorBrush.ColorProperty, state, AccentState.GlassProperty);
        resources["Dock.AccentText"] = Bound(new SolidColorBrush(), SolidColorBrush.ColorProperty, state, AccentState.TextProperty);
        resources["Dock.OnAccent"] = Bound(new SolidColorBrush(), SolidColorBrush.ColorProperty, state, AccentState.OnAccentProperty);
        resources["Dock.AccentGlow"] = glow;
        state_ = state;
        return state;
    }

    static T Bound<T>(T target, DependencyProperty property, AccentState source, DependencyProperty from)
        where T : DependencyObject
    {
        BindingOperations.SetBinding(target, property, new Binding { Source = source, Path = new PropertyPath(from) });
        return target;
    }

    static void Fade(AccentState state, DependencyProperty property, Color to, TimeSpan duration)
    {
        if (duration == TimeSpan.Zero)
        {
            state.BeginAnimation(property, null);
            state.SetValue(property, to);
            return;
        }
        // From is left out: the fade starts at the colour showing now, even mid-fade.
        state.BeginAnimation(property, new ColorAnimation(to, duration)
        {
            EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut },
        });
    }

    sealed class AccentState : Animatable
    {
        public static readonly DependencyProperty AccentProperty = Register("Accent");
        public static readonly DependencyProperty GlassProperty = Register("Glass");
        public static readonly DependencyProperty OnAccentProperty = Register("OnAccent");
        public static readonly DependencyProperty TextProperty = Register("Text");
        public static readonly DependencyProperty GlowProperty = Register("Glow");
        public static readonly DependencyProperty GlowEdgeProperty = Register("GlowEdge");

        static DependencyProperty Register(string name) =>
            DependencyProperty.Register(name, typeof(Color), typeof(AccentState), new PropertyMetadata(Colors.Transparent));

        protected override Freezable CreateInstanceCore() => new AccentState();
    }

    static Color WithAlpha(Color c, byte a) => Color.FromArgb(a, c.R, c.G, c.B);

    // The accent as text on the dark glass: dark accents are lifted toward white until they read.
    static Color AccentText(Color c)
    {
        double l = Luminance(c);
        if (l >= 0.18)
        {
            return c;
        }
        double t = Math.Min(0.55, (0.18 - l) * 3.5);
        byte Lift(byte v) => (byte)Math.Round(v + (255 - v) * t);
        return Color.FromRgb(Lift(c.R), Lift(c.G), Lift(c.B));
    }

    // Dark text on light accents, light text on dark ones (relative luminance, sRGB).
    static Color TextOn(Color c) => Luminance(c) > 0.30 ? DarkText : LightText;

    // Relative luminance (sRGB), 0 black to 1 white.
    static double Luminance(Color c)
    {
        static double Lin(byte v)
        {
            double s = v / 255.0;
            return s <= 0.04045 ? s / 12.92 : Math.Pow((s + 0.055) / 1.055, 2.4);
        }
        return 0.2126 * Lin(c.R) + 0.7152 * Lin(c.G) + 0.0722 * Lin(c.B);
    }
}
