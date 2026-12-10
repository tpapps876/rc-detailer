using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows.Forms;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.UI
{
    /// <summary>
    /// Pour editor: the recipe's steps on the left, the pours they make on the right (previewed by
    /// the engine after every change). Propose replaces the steps with the engine's proposal; steps
    /// are added from the selected pours (combine, split, sequence, rename) or from elements picked
    /// in Revit: the form then closes with
    /// DialogResult.Retry and the command reopens it after the pick. Revit-free: the command
    /// supplies the preview.
    /// </summary>
    internal sealed class PourEditorForm : Form
    {
        /// <summary>Pours made by a recipe, or the engine's error.</summary>
        public delegate (List<PourDto> Pours, string? Error) Previewer(JsonArray recipe);

        /// <summary>The engine's proposed recipe for the live model, or the engine's error.</summary>
        public delegate (JsonArray? Recipe, string? Error) Proposer();

        private readonly Previewer _preview;
        private readonly Proposer _propose;
        private readonly ListBox _steps = new() { Dock = DockStyle.Fill, IntegralHeight = false };
        private readonly ListBox _pours = new()
        {
            Dock = DockStyle.Fill, IntegralHeight = false, SelectionMode = SelectionMode.MultiExtended,
        };
        private readonly Label _status = new() { AutoSize = true, ForeColor = Color.DarkRed };
        private List<PourDto> _shown = new();

        public JsonArray Recipe { get; }

        public PourEditorForm(JsonArray recipe, Previewer preview, Proposer propose)
        {
            Recipe = recipe;
            _preview = preview;
            _propose = propose;
            Text = "RC Detailer: pours";
            Size = new Size(1000, 600);
            StartPosition = FormStartPosition.CenterScreen;

            var split = new SplitContainer { Dock = DockStyle.Fill, SplitterDistance = 480 };
            split.Panel1.Controls.Add(_steps);
            split.Panel1.Controls.Add(new Label { Text = "Recipe steps (replayed in order)", Dock = DockStyle.Top });
            split.Panel2.Controls.Add(_pours);
            split.Panel2.Controls.Add(new Label { Text = "Pours (casting order)", Dock = DockStyle.Top });

            var buttons = new FlowLayoutPanel { Dock = DockStyle.Bottom, AutoSize = true };
            void Add(string text, Action action) =>
                buttons.Controls.Add(new Button { Text = text, AutoSize = true }.With(b => b.Click += (_, _) => action()));
            Add("Propose", ProposeAll);
            Add("Combine picked...", () => { DialogResult = DialogResult.Retry; Close(); });
            Add("Combine selected...", CombineSelected);
            Add("Split...", SplitSelected);
            Add("Sequence...", SequenceSelected);
            Add("Rename...", RenameSelected);
            Add("Remove step", () => MoveStep(0));
            Add("Step up", () => MoveStep(-1));
            Add("Step down", () => MoveStep(1));
            var ok = new Button { Text = "Save", DialogResult = DialogResult.OK };
            var cancel = new Button { Text = "Cancel", DialogResult = DialogResult.Cancel };
            buttons.Controls.Add(ok);
            buttons.Controls.Add(cancel);
            buttons.Controls.Add(_status);
            AcceptButton = ok;
            CancelButton = cancel;

            Controls.Add(split);
            Controls.Add(buttons);
            Refresh(-1);
        }

        /// <summary>Pours holding any of the given elements (pour sourceElements), from the last preview.</summary>
        public List<string> PoursOf(IEnumerable<string> elementIds)
        {
            var ids = new HashSet<string>(elementIds);
            return _shown.Where(p => p.SourceElements.Any(ids.Contains)).Select(p => p.Id).ToList();
        }

        private List<PourDto> Selected() => _pours.SelectedIndices.Cast<int>().Select(i => _shown[i]).ToList();

        private PourDto? One()
        {
            var sel = Selected();
            if (sel.Count == 1) return sel[0];
            _status.Text = "Select one pour.";
            return null;
        }

        /// <summary>Replaces the steps with the engine's proposal (floors, lifts, kickers, casting
        /// order), after asking when there are steps to lose. Nothing is stored until Save.</summary>
        private void ProposeAll()
        {
            if (Recipe.Count > 0 &&
                MessageBox.Show(this, $"Replace the {Recipe.Count} recipe step(s) with the proposed pours?\n" +
                                      "The stored recipe only changes when you press Save.",
                                "Propose pours", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
                return;
            var (proposal, error) = _propose();
            if (proposal == null)
            {
                _status.Text = error ?? "The engine proposed no pours.";
                return;
            }
            Recipe.Clear();
            foreach (var op in proposal) Recipe.Add(op?.DeepClone());
            Refresh(-1);
        }

        private void CombineSelected()
        {
            var sel = Selected();
            if (sel.Count < 2)
            {
                _status.Text = "Select two or more pours.";
                return;
            }
            var v = Prompt.Show("Combine pours", ("New pour id", string.Join("+", sel.Select(p => p.Name))));
            if (v == null || v[0].Length == 0) return;
            AddStep(PourRecipe.Combine(sel.Select(p => p.Id), v[0]));
        }

        private void SplitSelected()
        {
            if (One() is not { } p) return;
            var v = Prompt.Show($"Split {p.Name}", ("Axis (X, Y, Z) or a raking plane's normal \"nx ny nz\"", "Z"),
                                ("At (mm), or for a raking plane a point on it \"x y z\"", ""),
                                ("Low side id", p.Name + "-A"), ("High side id", p.Name + "-B"));
            if (v == null) return;
            if (Numbers(v[0]) is { } normal)
            {
                if (Numbers(v[1]) is not { } point)
                {
                    _status.Text = "A raking plane needs its normal and a point, each as three numbers (mm).";
                    return;
                }
                AddStep(PourRecipe.SplitTilted(p.Id, normal, point, v[2], v[3]));
                return;
            }
            var axis = v[0].ToUpperInvariant();
            if (axis is not ("X" or "Y" or "Z") ||
                !double.TryParse(v[1], NumberStyles.Float, CultureInfo.InvariantCulture, out var at))
            {
                _status.Text = "Axis must be X, Y or Z and the position a number (mm).";
                return;
            }
            AddStep(PourRecipe.Split(p.Id, axis, at, v[2], v[3]));
        }

        /// <summary>Three numbers separated by spaces or commas, or null.</summary>
        private static double[]? Numbers(string text)
        {
            var parts = text.Split(new[] { ' ', ',' }, StringSplitOptions.RemoveEmptyEntries);
            if (parts.Length != 3) return null;
            var values = new double[3];
            for (var i = 0; i < 3; i++)
                if (!double.TryParse(parts[i], NumberStyles.Float, CultureInfo.InvariantCulture, out values[i])) return null;
            return values;
        }

        private void SequenceSelected()
        {
            if (One() is not { } p) return;
            var v = Prompt.Show($"Casting order of {p.Name}", ("Sequence", p.Sequence.ToString(CultureInfo.InvariantCulture)));
            if (v == null) return;
            if (!int.TryParse(v[0], out var seq))
            {
                _status.Text = "Sequence must be a whole number.";
                return;
            }
            AddStep(PourRecipe.Sequence(p.Id, seq));
        }

        private void RenameSelected()
        {
            if (One() is not { } p) return;
            var v = Prompt.Show($"Rename {p.Name}", ("Name", p.Name));
            if (v == null || v[0].Length == 0) return;
            AddStep(PourRecipe.Rename(p.Id, v[0]));
        }

        private void AddStep(JsonObject op)
        {
            Recipe.Add(op);
            Refresh(Recipe.Count - 1);
        }

        /// <summary>0 removes the selected step; -1 / +1 moves it up / down.</summary>
        private void MoveStep(int by)
        {
            var i = _steps.SelectedIndex;
            if (i < 0) return;
            var node = Recipe[i];
            Recipe.RemoveAt(i);
            if (by == 0)
            {
                Refresh(Math.Min(i, Recipe.Count - 1));
                return;
            }
            var to = Math.Clamp(i + by, 0, Recipe.Count);
            Recipe.Insert(to, node);
            Refresh(to);
        }

        /// <summary>Re-lists the steps and previews the pours.</summary>
        private void Refresh(int selectStep)
        {
            var (pours, error) = _preview(Recipe);
            _shown = pours.OrderBy(p => p.Sequence).ThenBy(p => p.Name).ToList();
            var names = _shown.ToDictionary(p => p.Id, p => p.Name);
            _steps.Items.Clear();
            foreach (var op in Recipe) _steps.Items.Add(PourRecipe.Describe(op, names));
            if (selectStep >= 0 && selectStep < _steps.Items.Count) _steps.SelectedIndex = selectStep;
            _pours.Items.Clear();
            foreach (var p in _shown)
                _pours.Items.Add($"{p.Sequence}. {p.Name}  [{p.Kind}, {p.SourceElements.Count} element(s)]");
            _status.Text = error ?? "";
        }
    }

    internal static class ControlExtensions
    {
        public static T With<T>(this T control, Action<T> setup) where T : Control
        {
            setup(control);
            return control;
        }
    }
}
