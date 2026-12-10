using RcDetailer.Revit.Exchange;
using Xunit;

namespace RcDetailer.Revit.Tests
{
    public sealed class PourRecipeTests
    {
        // Start of the engine's rcd.recipe/1 answer for the two storey column example
        // (rcd_propose_pours), as the pour editor receives it.
        private const string Proposal = @"{""pourRecipe"":[
            {""high"":""C1-rest1"",""low"":""C1-node1"",""op"":""split"",""plane"":{""axis"":""Z"",""value"":275.0},""pour"":""C1""},
            {""id"":""L1"",""op"":""combine"",""pours"":[""GF"",""C1-node1""]},
            {""name"":""Floor 1 (+200)"",""op"":""rename"",""pour"":""L1""},
            {""op"":""sequence"",""pour"":""L1"",""value"":2}],
            ""schema"":""rcd.recipe/1""}";

        [Fact]
        public void ReadsAProposedRecipe()
        {
            var recipe = Json.ReadRecipe(Proposal);
            Assert.Equal("rcd.recipe/1", recipe.Schema);
            Assert.Equal(4, recipe.PourRecipe.Count);
        }

        [Fact]
        public void DescribesEachProposedStep()
        {
            var steps = Json.ReadRecipe(Proposal).PourRecipe;
            Assert.Equal("split C1 at Z 275 -> C1-node1 | C1-rest1", PourRecipe.Describe(steps[0]));
            Assert.Equal("combine GF + C1-node1 -> L1", PourRecipe.Describe(steps[1]));
            Assert.Equal("rename L1 to Floor 1 (+200)", PourRecipe.Describe(steps[2]));
            Assert.Equal("sequence L1 = 2", PourRecipe.Describe(steps[3]));
        }

        [Fact]
        public void AnEmptyAnswerIsAnEmptyRecipe()
        {
            Assert.Empty(Json.ReadRecipe("{}").PourRecipe);
        }
    }
}
