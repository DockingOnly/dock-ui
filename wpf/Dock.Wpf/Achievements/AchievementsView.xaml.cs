using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Animation;

namespace DockUi;

public partial class AchievementsView : UserControl
{
    public static readonly DependencyProperty SummaryProperty = DependencyProperty.Register(
        nameof(Summary), typeof(AchievementSummary), typeof(AchievementsView),
        new PropertyMetadata(null, (o, _) => ((AchievementsView)o).OnSummaryChanged()));

    public static readonly DependencyProperty ProductProperty = DependencyProperty.Register(
        nameof(Product), typeof(string), typeof(AchievementsView), new PropertyMetadata(""));

    public static readonly DependencyProperty ShowCloseProperty = DependencyProperty.Register(
        nameof(ShowClose), typeof(bool), typeof(AchievementsView),
        new PropertyMetadata(true, (o, e) => ((AchievementsView)o).CloseButton.Visibility =
            (bool)e.NewValue ? Visibility.Visible : Visibility.Collapsed));

    /// <summary>From AchievementStore.Load. Null shows the "play once first" message.</summary>
    public AchievementSummary? Summary
    {
        get => (AchievementSummary?)GetValue(SummaryProperty);
        set => SetValue(SummaryProperty, value);
    }

    /// <summary>The game's name, over the title in the accent colour.</summary>
    public string Product { get => (string)GetValue(ProductProperty); set => SetValue(ProductProperty, value); }

    public bool ShowClose { get => (bool)GetValue(ShowCloseProperty); set => SetValue(ShowCloseProperty, value); }

    /// <summary>The close button or Esc: the launcher goes back to wherever it was.</summary>
    public event EventHandler? CloseRequested;

    /// <summary>Shown when there is no list yet.</summary>
    public string EmptyText { get; set; } = "Play once and your achievements will show up here.";

    int tab_;
    double shownAt_;  // seconds, for the rows arriving one after another

    public AchievementsView()
    {
        InitializeComponent();
        Loaded += (_, _) =>
        {
            MoveThumb(animate: false);
            Replay();
        };
    }

    /// <summary>Plays the opening again (ring filling, rows arriving): call when the view is
    /// shown again after being hidden.</summary>
    public void Replay()
    {
        shownAt_ = Now();
        Fill();
        double fraction = Summary?.Fraction ?? 0;
        Ring.BeginAnimation(ProgressRing.FractionProperty, new DoubleAnimation(0, fraction, TimeSpan.FromSeconds(0.9))
        {
            BeginTime = TimeSpan.FromSeconds(0.1),
            EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut },
        });
        Focus();
    }

    void OnSummaryChanged()
    {
        var s = Summary;
        SummaryText.Text = s is null ? "Not played yet" : $"{s.Earned} of {s.Total} unlocked";
        PointsText.Text = s is null ? "" : $"{s.EarnedPoints} / {s.TotalPoints} G";
        Percent.Text = s is null ? "–" : $"{Math.Round(s.Fraction * 100)}%";
        CountAll.Text = s is null ? "" : $"  {s.Total}";
        CountUnlocked.Text = s is null ? "" : $"  {s.Earned}";
        CountLocked.Text = s is null ? "" : $"  {s.Total - s.Earned}";
        if (IsLoaded)
        {
            Replay();
            Dispatcher.BeginInvoke(() => MoveThumb(animate: false));
        }
    }

    void Fill()
    {
        var entries = Summary?.Entries ?? Array.Empty<AchievementEntry>();
        var shown = tab_ switch
        {
            1 => entries.Where(e => e.Unlocked).ToList(),
            2 => entries.Where(e => !e.Unlocked).ToList(),
            _ => entries.ToList(),
        };
        List.ItemsSource = shown;
        Scroll.ScrollToTop();
        Empty.Text = Summary is null ? EmptyText
            : !entries.Any() ? "This game has no achievements."
            : tab_ == 1 ? "Nothing unlocked yet. Go play!" : "All unlocked. Nice!";
        Empty.Visibility = shown.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    void Tab_Checked(object sender, RoutedEventArgs e)
    {
        if (!IsInitialized || List == null) return;
        tab_ = sender == TabUnlocked ? 1 : sender == TabLocked ? 2 : 0;
        shownAt_ = Now();
        Fill();
        MoveThumb(animate: true);
    }

    RadioButton SelectedTab => tab_ switch { 1 => TabUnlocked, 2 => TabLocked, _ => TabAll };

    // The selection chip glides to the chosen tab (eased like the in-game one).
    void MoveThumb(bool animate)
    {
        var tab = SelectedTab;
        if (tab.ActualWidth <= 0) return;
        var parent = (UIElement)Thumb.Parent;
        double x = tab.TransformToAncestor(parent).Transform(new Point(0, 0)).X;
        Thumb.Height = tab.ActualHeight;
        var ease = new CubicEase { EasingMode = EasingMode.EaseOut };
        var time = animate ? TimeSpan.FromSeconds(0.28) : TimeSpan.Zero;
        ThumbX.BeginAnimation(TranslateTransform.XProperty, new DoubleAnimation(x, time) { EasingFunction = ease });
        Thumb.BeginAnimation(WidthProperty, new DoubleAnimation(tab.ActualWidth, time) { EasingFunction = ease });
    }

    // Rows arrive one after another: a short slide from the right and a fade, the first ten
    // staggered, the rest together.
    void Row_Loaded(object sender, RoutedEventArgs e)
    {
        if (sender is not FrameworkElement row) return;
        // Each row its own transform: one set in the template would be shared and frozen.
        var slide = new TranslateTransform();
        row.RenderTransform = slide;
        int index = List.ItemContainerGenerator.IndexFromContainer(
            List.ItemContainerGenerator.ContainerFromItem(row.DataContext));
        double since = Now() - shownAt_;
        double delay = Math.Max(0, 0.06 + Math.Min(Math.Max(index, 0), 10) * 0.03 - since);
        var begin = TimeSpan.FromSeconds(delay);
        var ease = new CubicEase { EasingMode = EasingMode.EaseOut };
        row.Opacity = 0;
        row.BeginAnimation(OpacityProperty, new DoubleAnimation(0, 1, TimeSpan.FromSeconds(0.35)) { BeginTime = begin, EasingFunction = ease });
        slide.BeginAnimation(TranslateTransform.XProperty, new DoubleAnimation(12, 0, TimeSpan.FromSeconds(0.35)) { BeginTime = begin, EasingFunction = ease });
    }

    void Close_Click(object sender, RoutedEventArgs e) => CloseRequested?.Invoke(this, EventArgs.Empty);

    protected override void OnPreviewKeyDown(KeyEventArgs e)
    {
        base.OnPreviewKeyDown(e);
        switch (e.Key)
        {
            case Key.Escape:
                CloseRequested?.Invoke(this, EventArgs.Empty);
                e.Handled = true;
                break;
            case Key.Left when tab_ > 0:
                Select(tab_ - 1);
                e.Handled = true;
                break;
            case Key.Right when tab_ < 2:
                Select(tab_ + 1);
                e.Handled = true;
                break;
        }
    }

    void Select(int tab) => (tab switch { 1 => TabUnlocked, 2 => TabLocked, _ => TabAll }).IsChecked = true;

    static double Now() => Environment.TickCount64 / 1000.0;
}

/// <summary>Upper-cases text for captions (WPF has no text-transform).</summary>
public sealed class UpperCase : IValueConverter
{
    public static readonly UpperCase Instance = new();

    public object Convert(object value, Type targetType, object parameter, CultureInfo culture) =>
        (value as string)?.ToUpper(CultureInfo.CurrentCulture) ?? "";

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture) =>
        Binding.DoNothing;
}
